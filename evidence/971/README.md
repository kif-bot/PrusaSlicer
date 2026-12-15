# #971: the command line starts many more threads and malloc arenas than 2.9.7

Phase A: diagnosis and proposal. There is no fix commit. The prototype below was built and measured locally
and is not pushed.

- **Sources:** master 387bb12c3e, Release. Master is now 40fb171eca (it adds #976 and #972). None of the files
  named here changed between the two, so the line numbers hold for both.
- **Renderer:** the build environment has no GPU (no `/dev/dri`). Every run with a context used Mesa 26.2.4
  `llvmpipe` (LLVM 22.1.2, 32 CPUs), as `results/gl-lines.txt` shows. A real GPU driver was not measured.
- **Units:** values are in GiB (2^30 bytes) unless marked otherwise.

## Summary

- **Cause:** the 3.0 command line creates its offscreen OpenGL context at start for every run that slices.
  - It does so even when no thumbnail is requested, and even for SLA, which renders none.
  - On a software driver, Mesa then starts 2 threads per CPU (64 here) and 1 disk cache thread.
  - Each thread gets a glibc malloc arena, and each arena reserves 64 MiB heaps.
  - Before anything is sliced, master holds 7.4 GiB of address space, 99 threads and about 96 arena heaps. Without
    the Mesa threads it holds 2.6–3.0 GiB and 34–37 threads.
- **The ~36 unnamed threads:**
  - 32 of them are also Mesa threads: their count follows `LP_NUM_THREADS` like the `llvmpipe` ones.
  - The other 4 belong to the application: the main thread, the slicing thread of `BackgroundProcess`, the
    app-instance listener, and a job or timer thread.
  - There is no thread pool in the application layer, and Connect/HTTP starts no threads here.
  - TBB has its 31 workers, as in 2.9.7.
- **Thumbnails are requested by default:** every Prusa printer profile requests them (MK3 `160x120/PNG`; MK4,
  CORE One, XL and MINI QOI and PNG). "No thumbnails" therefore means `--thumbnails ""` or a printer without
  thumbnails. A lazy context alone would not help the usual run.
- **Recommendation:** keep `llvmpipe` on the calling thread in the command line, with `LP_NUM_THREADS=0` unless
  the user has set it.
  - The prototype brings the 3.0 command line to 35–37 threads, against 32 in 2.9.7.
  - Address space falls by 4.5 GiB, both before slicing and at the peak.
  - The #284 bin, which hit `bad_alloc` at the 24 GiB limit, then finishes.
  - Thumbnails are byte-identical and the G-code is identical.
- **Follow-up:** make the context lazy, so that runs without thumbnails and SLA runs create no context at all.

## Q1: why the command line creates an OpenGL context

The context is created for every run that slices:

1. `src/slic3r-app-launcher/src/Slic3r/App/Launcher/main.cpp:162` calls `Slic3r::App::CLI::run()`.
2. `src/slic3r-app-cli/src/Slic3r/App/CLI/CLIApp.cpp:209` constructs `CLIRuntime`, before the presets and the
   input are loaded.
3. `src/slic3r-app-cli/src/Slic3r/App/CLI/CLIRuntime.cpp:395-404`: `if (action.slice || action.export_gcode ||
   action.export_sla)` calls `start_renderer()`. The condition is the action only. The `thumbnails` option is
   not known yet, because nothing is loaded.
4. `CLIRuntime.cpp:166-186`: `CLIThumbnailImageGenerator::start_renderer()` calls the context provider, then
   builds the `Renderer` (`:95-109`). The renderer holds the desktop app's `PlaterScenePresenter` and
   `ThumbnailImageGenerator`.
5. `CLIRuntime.cpp:63-80`: `process_offscreen_context()` creates the context once per process.
6. `src/slic3r-platform/src/Slic3r/App/Platform/OffscreenGLContext.cpp:67-95`: `OffscreenGLContext::create()`
   makes the native context, loads GLEW, checks for OpenGL 3.3 and compiles all shaders
   (`Render::initialize_render()`).
7. `src/slic3r-platform/src/Slic3r/App/Platform/NativeGLContextEGL.cpp:335-361`: EGL on the surfaceless platform,
   then on the default display. Mesa creates the driver screen in `eglInitialize` (`:234`), and `llvmpipe`
   starts its threads there.

Why it is created early:
- The context was added by the fork itself: commit 42ca6a2d68, "CLI: Render the G-code thumbnails in an offscreen
  OpenGL context", #80, merged in #646.
- Its message says that the presenter is created before the input is loaded, "so it observes every project".
- `PlaterScenePresenter` builds each project's scene from the load events. Its constructor catches up only the
  selected project (`src/slic3r-shared/src/Slic3r/App/Plater/PlaterScenePresenter.cpp:176`, `:194-226`). Its
  event handlers work on the selected project's scene (`scene()`, for example `:1421`, `:1632`).

When thumbnails are actually requested:
- `src/libslic3r/src/libslic3r/Print.cpp:2102-2107`: `Print::slice()` calls `request_thumbnails()` with the
  `thumbnails` option and the post-processors' sizes (`m_post_process_plan.thumbnail_sizes()`).
- With no size it returns an empty result without asking the generator (`:2010-2017`). Otherwise it queues one
  request (`:2020-2035`).
- SLA never asks: `SLAPrint::slice()` ignores the generator (`src/libslic3r/src/libslic3r/SLAPrint.cpp:1260-1263`).

So:

| run | thumbnails requested | context on master |
|---|---|---|
| FFF, any Prusa printer profile (default) | yes (`thumbnails` from the profile) | created at start |
| FFF with `--thumbnails ""` and no post-processor thumbnails | no | created at start, unused |
| SLA export | no | created at start, unused |
| no slicing action (`--info`, model exports, subcommands) | no | not created |

Other points:
- **Binary G-code** uses the same `thumbnails` option. The MK4 default (binary G-code, four thumbnails) behaves
  like MK3S (`cube-mk4-*` in the tables).
- **No OpenGL driver:** the command line warns once and writes the G-code without thumbnails
  (`cube-master-noctx-thumb`: exit 0, 0 thumbnails, warning in `results/gl-lines.txt`).
- **2.9.7** never rendered thumbnails on the command line. It only resized the preview stored in a 3MF
  (`src/CLI/ProcessActions.cpp`, `get_thumbnail_generator_cli`, public 2.9.7 tag). Its G-codes have 0 thumbnails
  (`results/headers.txt`).

## Q2: where the threads come from

Thread names, folded (`llvmpipe-12` becomes `llvmpipe`), at "loaded" (before slicing) and at "exported". The full
list is in `results/phases.md`.

| run | loaded | exported |
|---|---|---|
| master, cube | 66 unnamed, 32 `llvmpipe`, 1 `disk$` | 36 unnamed, 32 `llvmpipe`, 31 `slic3r_tbb`, 1 `disk$` |
| master `--thumbnails ""` | the same | the same |
| master, no driver | 35 unnamed | 31 `slic3r_tbb`, 4 unnamed |
| master `LP_NUM_THREADS=0` / prototype | 34–36 unnamed, 1 `disk$` | 31 `slic3r_tbb`, 2–4 unnamed, 1 `disk$` |
| prototype, `LP_NUM_THREADS=4` set by the user (kept) | 39 unnamed, 4 `llvmpipe`, 1 `disk$` | the same |
| 2.9.7 | 1 `slic3r_main` | 31 `slic3r_tbb`, 1 `slic3r_main` |

Reading the table:
- **Mesa:** `llvmpipe` starts one named rasterizer thread and one unnamed worker per `LP_NUM_THREADS`. The default
  is the CPU count: 32 + 32 here, 0 with `LP_NUM_THREADS=0`, and 4 + 4–5 with `4`. Mesa also starts a shader disk
  cache thread, `disk$`.
- **TBB:** 31 workers, the same as 2.9.7. They already exist, still unnamed, while the input loads, and they are
  named `slic3r_tbb` when slicing starts (`name_tbb_thread_pool_threads_set_locale()`,
  `src/libslic3r/src/libslic3r/Thread.cpp:226`, called from `Print.cpp:1793`). That is why "loaded" shows 66
  unnamed: 31 TBB, 32 Mesa and the application's threads.
- **Application, 4 threads:**
  - the main thread;
  - the slicing `JThread` of `BackgroundProcess`
    (`src/slic3r-shared/src/Slic3r/Biz/Slicing/BackgroundProcess.cpp:255`);
  - the app-instance listener (`AppInstanceMessageHandlerLinux.cpp:253`);
  - the job manager or timer queue (`src/slic3r-platform/src/Slic3r/Biz/Platform/TimerQueue.cpp:14`).
- **Not found:** no thread pool in the application layers, and no Connect/HTTP threads in a command-line run.
- **Arenas:** every thread that allocates gets an arena, up to 8 per CPU. With the Mesa threads gone, 3.0 has 35–37
  threads against 32 in 2.9.7.
- **Remaining difference:** 3.0 slices on a worker thread, while 2.9.7 slices on its main thread. So the large
  slicing allocations land in thread arenas in 3.0 (265–289 arena heaps at the `bin_s24_h60` peak) and in the main
  heap in 2.9.7 (27). This is the #284 seam placer memory, which #976 reduced. It is not a thread count problem.

## Q3: can the context be lazy, and what would break

Yes, but not as a small change.

- **Catch-up:** the scene presenter learns the projects from the load events. A presenter created late would have
  to rebuild every loaded project's scene, not only the selected one.
  - Today the catch-up (`load_selected_project()`) covers the selected project only.
  - The event handlers write into the selected project's scene.
  - A run with several projects (several inputs, multi-bed 3MF) would render empty thumbnails for the others
    unless `PlaterScenePresenter` gains a catch-up of every project. It lives in `slic3r-shared` and is shared
    with the desktop app.
- **Thread hop:** the request arrives on the slicing thread (`Print::slice()`), but the renderer belongs to the main
  thread. Creating it lazily needs a dispatch to the main thread and a wait. That is safe only while the main
  thread pumps its dispatcher. Alternatively, decide before slicing in `process_actions()` from the resolved
  configuration (`thumbnails` and post-processor sizes); that also needs the catch-up.
- **What would not break:**
  - Headless servers without a driver already work (warning, G-code without thumbnails).
  - The warning would come at the first request instead of at start; it is already printed only then.
  - No command-line option other than thumbnail rendering uses OpenGL.
  - The CLI tests that require a context (`SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`) need the renderer to be created
    when they ask for thumbnails.
- **Gain:** none for the usual run, because default profiles request thumbnails. It does help runs without
  thumbnails, SLA runs, and real GPU drivers, which start their own threads that `LP_NUM_THREADS` does not
  limit.

## Measurements

- **How:** `scripts/run.sh` runs every case one at a time, after a warm-up run that copies the system presets and
  fills the shader cache. `scripts/probe.py` samples `/proc/<pid>/status` and `/proc/<pid>/maps` every 0.2 s, and
  the thread names every 0.5 s.
- **Limits:** each run had a 24 GiB address-space limit (`RLIMIT_AS`, the #284 limit) and a timeout. The job had a
  20 GiB memory ceiling.
- **Settings:** MK3S 0.4, 0.20 mm QUALITY, Generic PLA, `--loglevel 4`. The bins use `--center 125,105 --skirts 0`.
- **2.9.7:** the public tag with its own `PrusaResearch.ini`, `model:MK3S = 0.4` in its `PrusaSlicer.ini`, and
  `printer_settings_id = Original Prusa i3 MK3S & MK3S+` checked in every G-code header (`results/headers.txt`).
  Its bins use a 400 mm bed, as in #284. The bed does not change the memory.
- **Phases** (`scripts/phases.py`, from the log markers):
  - start: the first sample after 1 s;
  - loaded: just before "Starting the slicing process";
  - exported: after the last "Finished processing gcode";
  - exit: the last sample.
- **Cells:** VmSize / RSS, then threads. "Heaps" are glibc arena heaps of 64 MiB. Peak RSS is VmHWM.
- **Variants:**
  - **no ctx:** no EGL vendor (`__EGL_VENDOR_LIBRARY_FILENAMES` set to a missing file), so no context, with
    `--thumbnails ""`. This is what a lazy context gives a run without thumbnails.
  - **LP=0:** master with `LP_NUM_THREADS=0` in the environment.
  - **proto:** the prototype.

### 20 mm cube (`tests/data/20mm_cube.obj`)

| run | start | loaded | exported | peak VmSize | peak RSS | peak threads | heaps | wall s |
|---|---|---|---|---|---|---|---|---|
| master | 7.37 / 0.88, 99 | 7.54 / 0.94, 99 | 7.58 / 0.98, 100 | 7.58 | 0.98 | 100 | 97 | 3 |
| master `--thumbnails ""` | 7.43 / 0.63, 99 | 7.60 / 0.93, 99 | 7.67 / 0.94, 98 | 7.67 | 0.94 | 100 | 99 | 4 |
| master, no ctx | 2.59 / 0.81, 34 | 2.66 / 0.81, 35 | 2.67 / 0.82, 33 | 2.67 | 0.82 | 35 | 34 | 2 |
| master, LP=0 | 2.87 / 0.74, 35 | 2.98 / 0.93, 36 | 3.01 / 0.97, 34 | 3.01 | 0.97 | 36 | 33 | 3 |
| **proto** | 2.86 / 0.74, 35 | 2.98 / 0.93, 35 | 3.01 / 0.97, 34 | **3.01** | 0.97 | **36** | 33 | 3 |
| proto `--thumbnails ""` | 2.87 / 0.68, 35 | 3.04 / 0.94, 35 | 3.04 / 0.95, 34 | 3.04 | 0.95 | 36 | 33 | 3 |
| proto, user `LP_NUM_THREADS=4` | 3.45 / 0.52, 43 | 3.57 / 0.96, 44 | 3.59 / 0.98, 43 | 3.59 | 0.98 | 44 | 41 | 3 |
| master, MK4 defaults (binary G-code) | 7.37 / 0.59, 99 | 7.55 / 0.94, 100 | 7.57 / 0.98, 98 | 7.57 | 0.98 | 100 | 97 | 4 |
| proto, MK4 defaults | 2.87 / 0.72, 35 | 2.97 / 0.93, 35 | 3.01 / 0.97, 34 | 3.01 | 0.97 | 36 | 32 | 3 |
| 2.9.7 | 0.32 / 0.26, 1 (0.2 s) | 1.32 / 0.27, 32 | - | 1.32 | 0.27 | 32 | 14 | 1 |

### bin_s24 (#284 model, 20 mm, about 1,100 holes per layer)

| run | start | loaded | exported | peak VmSize | peak RSS | peak threads | heaps | wall s |
|---|---|---|---|---|---|---|---|---|
| master | 7.50 / 0.77, 99 | 7.61 / 0.94, 99 | 13.86 / 6.52, 100 | 14.83 | 7.02 | 100 | 175 | 46 |
| master `--thumbnails ""` | 7.37 / 0.86, 99 | 7.55 / 0.95, 101 | 14.56 / 6.00, 100 | 15.00 | 6.47 | 101 | 179 | 60 |
| master, no ctx | 2.51 / 0.31, 34 | 2.66 / 0.81, 34 | 9.79 / 6.71, 35 | 10.05 | 6.90 | 35 | 103 | 115 |
| master, LP=0 | 2.87 / 0.56, 35 | 3.05 / 0.95, 37 | 9.54 / 6.58, 36 | 10.45 | 7.07 | 37 | 115 | 89 |
| master, `MALLOC_ARENA_MAX=8` | 2.14 / 0.82, 99 | 2.20 / 0.89, 100 | 9.40 / 6.43, 100 | 9.65 | 6.73 | 100 | 93 | 61 |
| **proto** | 2.93 / 0.72, 35 | 3.11 / 0.95, 36 | 10.11 / 6.78, 35 | **10.28** | 7.13 | **36** | 113 | 41 |
| proto `--thumbnails ""` | 2.98 / 0.94, 35 | 2.98 / 0.94, 35 | 10.07 / 6.77, 36 | 10.45 | 7.04 | 36 | 112 | 39 |
| 2.9.7 | 0.31 / 0.26, 1 | 0.32 / 0.26, 1 | 6.67 / 4.93, 32 | 7.39 | 5.53 | 32 | 30 | 43 |

### bin_s24_h60 (the #284 reproducer, 60 mm, 24 GiB address-space limit)

| run | result | start | loaded | exported | peak VmSize | peak RSS | peak threads | heaps | wall s |
|---|---|---|---|---|---|---|---|---|---|
| master | **bad_alloc** | 7.46 / 0.93, 99 | 7.49 / 0.95, 99 | - | 24.00 (limit) | 13.74 | 100 | 324 | 90 |
| master `--thumbnails ""` | **bad_alloc** | 7.37 / 0.61, 99 | 7.48 / 0.94, 99 | - | 23.99 (limit) | 13.66 | 100 | 323 | 88 |
| master, no ctx | finishes | 2.60 / 0.81, 35 | 2.66 / 0.82, 36 | 21.93 / 15.76, 35 | 22.63 | 16.23 | 36 | 260 | 124 |
| master, LP=0 | finishes | 2.88 / 0.91, 35 | 2.99 / 0.94, 35 | 22.38 / 15.81, 36 | 22.99 | 16.33 | 36 | 289 | 125 |
| **proto** | **finishes** | 2.87 / 0.91, 35 | 3.05 / 0.95, 37 | 22.54 / 15.93, 36 | **23.14** | 16.33 | **37** | 265 | 135 |
| proto `--thumbnails ""` | finishes | 2.86 / 0.23, 35 | 3.05 / 0.95, 37 | 22.42 / 16.51, 36 | 23.27 | 17.07 | 37 | 288 | 153 |
| 2.9.7 | finishes | 0.32 / 0.26, 1 | 0.32 / 0.26, 1 | 17.97 / 12.89, 32 | 18.40 | 13.74 | 32 | 27 | 131 |

`results/phases.md` has every run with the "sliced" and "exit" phases and the arena heap count at each phase.

What the numbers show:
- **Before slicing**, master holds 7.4–7.6 GiB of address space with 99 threads, whatever the model and whether or
  not thumbnails are requested. Without the Mesa threads (proto, LP=0, no context) it holds 2.6–3.1 GiB with 34–37
  threads.
- **At the peak**, the prototype holds 4.5 GiB less address space than master on bin_s24 (10.3 against 14.8). On
  bin_s24_h60 it finishes where master hits the 24 GiB limit.
  - The margin is small (23.1 GiB). The rest is the #284 seam placer memory, fixed by #976, which is now on master;
    #284's Phase B measured 15.0 GiB with that fix on this model.
  - 2.9.7 peaks at 18.4 GiB, because its slicing memory lands in the main heap.
- **Output unchanged:**
  - Thumbnail blocks are byte-identical between master, LP=0, the prototype and the prototype with `LP=4`, on all
    three models (`results/thumbs.sha256`).
  - The G-code of the cube is identical between master and the prototype except for the two date lines
    (`results/gcode-diff-cube.txt`, `scripts/diff_cube.sh`).
  - The MK4 binary G-codes have the same size (390,641 bytes).
  - The normalized hashes of the main job are not comparable: that filter kept the date of the JSON block. It is
    fixed in `scripts/run.sh` for reruns.
- **Peak RSS** is about the same in every variant: the Mesa threads cost address space and arena heaps, not
  resident memory.
- **Time:** one run each, on a shared machine with other jobs running. Wall times are noisy: the same "no thumbnails,
  no Mesa threads" case took 39 s as `proto --thumbnails ""` and 115 s as `master, no ctx`. The prototype was not
  slower than master: cube 3 against 3 s, bin_s24 41 against 46 s. Rendering on the calling thread does not show.
- **`MALLOC_ARENA_MAX=8`** cuts address space as much as the prototype (9.65 GiB peak), but it keeps the 100
  threads and changes allocation for the whole process. Its time here, 61 s, is within the noise.
- **Exit:** the last sample comes during teardown and varies from run to run; see `results/phases.md`.

## Options

| option | pros | cons | risk | size |
|---|---|---|---|---|
| **A. Lazy context, only for thumbnails** | No context and no driver threads when nothing is rendered: `--thumbnails ""`, printers without thumbnails, SLA; real GPU drivers included | No gain for default Prusa profiles, which all request thumbnails. The scene presenter needs a catch-up of every loaded project (`slic3r-shared`, shared with the desktop app), or the first request needs a hop to the main thread and a wait. Error reporting moves to the first request | medium (wrong or empty thumbnails in multi-project runs if the catch-up misses state) | medium, about 150–250 lines with tests |
| **B. Limit `llvmpipe` threads (`LP_NUM_THREADS=0` unless set)** | Removes 64 of the 65 Mesa threads and their arenas on software OpenGL, which is the usual headless case: −4.5 GiB of address space, 36 threads against 100. Thumbnails byte-identical. Command line only; the user's value is kept | Mesa-specific; no effect on hardware drivers, whose threads were not measured. `setenv` must run before other threads use `getenv`. Child processes inherit it (G-code post-processing scripts) | low | small, about 20 lines plus a test |
| C. Cap malloc arenas (`mallopt(M_ARENA_MAX)` or `MALLOC_ARENA_MAX`) | Bounds address space whatever starts the threads: −5 GiB on bin_s24 with 8 | glibc only. A magic number that trades contention for space (#284: arena cap 2 took 3x as long). Leaves the 100 threads. Hides the cause, and affects the desktop app if done in the launcher | medium | small |
| D. `malloc_trim(0)` after large steps | Returns freed resident memory (#284 instrumentation: RSS 10.8 → 3.7 GiB after the seam placer on bin_s24_h40) | Does not reduce address space, so it does not prevent `bad_alloc` under `RLIMIT_AS`. Costs time; glibc only. An RSS question for the desktop app between slices, not this issue | low | small |
| E. Slice on the main thread in the command line, as 2.9.7 did | Slicing memory in the main heap, as in 2.9.7 | Against the 3.0 architecture (`BackgroundProcess`, job manager); large change | high | large |

## Recommendation

**B now, A as a follow-up.**
- B removes the regression where it shows: headless command-line servers on software OpenGL.
  - Threads go from 100 to 36 (2.9.7: 32).
  - Address space before slicing goes from 7.4 to 3.0 GiB (2.9.7: 0.3–1.3).
  - Thumbnails and G-code are unchanged.
- A is worth doing separately, for runs that request no thumbnails and for real GPU drivers. It needs the
  presenter catch-up described in Q3.
- C and D are not recommended for this issue.

Prototype (local branch, not pushed): `scripts/prototype.patch`, which sets `LP_NUM_THREADS=0` (unless set) at the
start of `CLI::run()` on Linux. The recommended fix moves the Mesa knowledge into the platform layer.

### File list for B

1. `src/slic3r-platform/include/Slic3r/App/Platform/OffscreenGLContext.hpp`: declare a function, for example
   `OffscreenGLContext::prefer_single_threaded_software_renderer()`. Its documentation says to call it before the
   first context and before other threads start.
2. `src/slic3r-platform/src/Slic3r/App/Platform/OffscreenGLContext.cpp`: define it. On the EGL platforms (Linux and
   BSD, not Windows, macOS or Emscripten) it calls `setenv("LP_NUM_THREADS", "0", 0)`, which keeps a value set by
   the user. A comment gives the reason (2 threads per CPU, each with its own arena).
3. `src/slic3r-app-cli/src/Slic3r/App/CLI/CLIApp.cpp`: call it at the start of `run()`, before `CLIRuntime` starts
   the job manager and the listeners.
4. `src/slic3r-app-cli/test/main.cpp`: call it as the launcher does, before the tests create the process context.
5. `src/slic3r-app-cli/test/Slic3r/App/CLI/CLIThumbnailTests.cpp`: a new test. After rendering thumbnails, no
   thread of the process is named `llvmpipe` (Linux; skipped without a context or when the renderer is not
   `llvmpipe`).
6. `src/slic3r-platform/test/Slic3r/App/Platform/OffscreenGLContextTests.cpp`: a new test. The function sets
   `LP_NUM_THREADS=0` when it is unset and keeps a value that is set. The test restores the environment.

Not touched: the desktop app (its canvas keeps `llvmpipe`'s threads for interactive rendering), the launcher, and
`slic3r-shared`.

Possible files for A, the follow-up, to be confirmed in its own design: `CLIRuntime.cpp/.hpp`,
`PlaterScenePresenter.cpp/.hpp` (catch-up of every loaded project), `ProcessActions.cpp` (decide before slicing),
`CLIThumbnailTests.cpp`.

## Files

- `scripts/`:
  - `probe.py`: runs one command under the limits and samples it.
  - `phases.py`: the phase table.
  - `make_launchers.sh`: builds the master and prototype launchers in one tree; only `CLIApp.cpp` differs.
  - `run.sh`: the measurement job.
  - `diff_cube.sh`: the direct G-code diff.
  - `prototype.patch`: the prototype.
- `models/`: `bin_s24.stl` and `bin_s24_h60.stl`, the generated models of `evidence/284` (same sha256).
- `results/`:
  - `runs.jsonl`: per run, exit code, wall time and peaks.
  - `phases.md`: all runs, all phases and thread names.
  - `samples/<run>.ts` and `.json`: the samples.
  - `headers.txt`: thumbnail count, printer and bed of every G-code, and the 2.9.7 configuration check.
  - `thumbs.sha256`: hashes of the thumbnail blocks.
  - `gcode-diff-cube.txt`: the direct diff.
  - `gl-lines.txt`: the OpenGL lines of the logs, counted.
  - `environment.txt`: CPUs, no `/dev/dri`, Mesa libraries.
