# #285 evidence: rotating an object about X or Y in the desktop app, then slicing

Upstream report: `prusa3d/PrusaSlicer#15857`. After an object is rotated with the rotation gizmo
about X or Y, the sliced preview is cut off, and saving and reloading the project fixes it.
The CLI does not reproduce it (see `evidence/33-triage`).

Candidates written down before the run:

- **(a)** The slice is stale after the gizmo's second transform: the drop to the bed after the
  release, in `RotationGizmo::on_mouse`.
- **(b)** The object is not dropped to the bed after a lay-flat.

**Result: neither reproduces on master, also when the bed was sliced before the rotation (run 4).** After every gizmo rotation, three things agree to within one layer:

- the slice of the desktop app (the exported G-code);
- the saved project;
- the analytic height.

The object is on the bed after the lay-flat and after the rotation.

## Setup

- Desktop app built from master `94d66dcfdf`. The #278 fix was reverted, so the tree is master as it was.
  - The scene and gizmo code (`Biz/Scene`, `App/Plater`) is unchanged on master `3eb457e631`.
  - Release build; `slic3r-app-launcher` sha256 `010f3c796f39…3016`.
- Headless: Xvfb at 1600 × 1000, openbox, software GL, a throwaway HOME, and the built-in test server (`--test`).
  - A first start writes the app configuration, which is then marked `initialized`.
  - The second start therefore shows no welcome or wizard. It uses the default printer "Prusa CORE One & One+ 0.4 HF".
- Generated models only (`models/`, written by `scripts/gen285.py`; heights in `models/index.json`):
  - `box_flat.stl`: a 60 × 20 × 10 mm box on the bed;
  - `box_tilt30.stl`: the same box turned 30° about X, resting on an edge.
- `scripts/gui285b.py` drives one scenario:
  1. Select the object, optionally lay it flat (`f`, then a click on the big face).
  2. Look along the axis and open the rotation gizmo (`r`).
  3. Find the ring and its handle in the screenshot, and drag the handle 45° about the ring centre.
  4. Close the gizmo, slice and export the G-code (Ctrl+G).
  5. Save the project (Ctrl+Shift+S) and read the object extents from the saved 3MF.
- `scripts/job_285.sh` runs the scenarios, each under `timeout 900`, in one job with a 20 GB memory limit.
  - It also reslices each saved project from the command line.
- The saved projects are not stored here, because they embed the absolute path of the source model.
  - Their extents are in each `results.json` (`saved_3mf`).
  - The G-code is reduced to its layer count and last `;Z:`.

## Results (`run3/<scenario>/results.json`, `steps.log`, screenshots 01–08)

| scenario | rotation | saved min z | saved height | analytic height | app G-code: layers, last z | CLI reslice of the saved project |
|---|---|---|---|---|---|---|
| `x45` | gizmo, 45° about X | 0.0 | 21.215 | 21.213 | 106, 21.2 | 106, 21.2 |
| `layflat_x45` | lay-flat, then gizmo 45° about X | 2.5e-8 | 21.245 | 21.213 | 106, 21.2 | 106, 21.2 |
| `y45` | gizmo, 45° about Y | 0.0 | 49.355 | 49.497 | 246, 49.2 | 246, 49.2 |
| `dialog_x45` | 45 typed into the X field of the rotation panel | 0.0 | 10.0 (not rotated) | 21.213 | 50, 10.0 | 50, 10.0 |

- The angles are about 45° (the drag is by mouse, so ±0.2°).
  - 45° about X sinks the box 5.6 mm below the bed about its centre; 45° about Y sinks it 19.7 mm.
  - In every case the object ends on the bed, so the drop after the release worked.
- `07_sliced.png` shows the full rotated box in the preview (x45: 106 layers, top 21.20 mm).
- Elapsed per scenario: 75, 91, 84 and 86 s. Each GUI run was bounded by `timeout 900` and the 20 GB job limit.
- `dialog_x45` does not count. The typed text did not reach the field: `steps.log` shows `0.00` before Enter, so the object was not rotated. That path was not exercised.

## Run 4: rotate an already sliced bed (`run4/<scenario>/`)

Both scenarios use `box_flat.stl` with auto-reslice on (the default):

1. Slice first (Slice button) and wait for the bed badge to read `SLICED` (`00_presliced.png`).
2. Go back to Prepare and rotate 45° with the gizmo handle, as in run 3.
3. Go to Preview without pressing Slice, and record the bed badge once a second (`auto_reslice_trace`).

| scenario | badge after the rotation | auto-reslice | saved min z | saved height | app G-code: layers, last z | CLI reslice of the saved project |
|---|---|---|---|---|---|---|
| `presliced_x45` | hidden (bed modified) | `SLICING`, then `SLICED` within 1.2 s | 0.0 | 21.215 | 106, 21.2 | 106, 21.2 |
| `presliced_y45` | hidden (bed modified) | `SLICING`, then `SLICED` within 1.0 s | 0.0 | 49.355 | 246, 49.2 | 246, 49.2 |
| `midslice_x45` | hidden (bed modified) | `SLICING`, then `SLICED` within 1.0 s | 0.0 | 21.215 | 106, 21.2 | 106, 21.2 |

- The rotation marks the sliced bed modified, and auto-reslice in Preview slices the rotated object.
- `07_sliced.png` shows the whole rotated box: 106 layers, top 21.20 mm.
- `midslice_x45` was meant to press the handle while the first slice is still running:
  1. find the handle;
  2. press Slice, which starts the slice and switches to Preview;
  3. go straight back to Prepare and drag.

  **The timing did not hit.** The 60 × 20 × 10 mm box slices in about 1 s, and the badge already read `SLICED` when the drag started, 1.24 s after Slice (`midslice_trace`). That scenario is therefore one more rotation of a sliced bed. A rotation during a running slice is not covered.
- Auto-slicing runs only while Preview is shown (`PreviewRenderModule`: `enable_auto_slicing` on activation, `disable_auto_slicing` on deactivation). Prepare has no control that starts a slice without switching to Preview.

## Driver runs before this one

- **Run 1:** the ring centre was fitted from the mean of the coloured pixels, which the handle skews. The drag missed the ring.
- **Run 2:** the ring was fitted (RANSAC), but the drag started on the ring line, which cannot be picked.
  - Only the handle nodes (cube and cones) have an AABB in `RotationGizmo.cpp` `build_rotate_node`.
  - The gizmo takes its axis from the hover (`on_transient_mouse`), so the press orbited the camera instead.
  - See `run2-x45/06_after_release.png`.
- **Run 3** (this one) presses on the handle.

No verdict of runs 1 and 2 is used.

## Not covered

- A rotation while a slice is still running: the generated box slices faster than the driver can get back to Prepare (run 4).
- The reporter's own geometry: only generated models are used.
- Other platforms and GPU drivers: Linux with software GL only.

## Side finding: `--no-binary-gcode` (filed as #965)

`bin/summary.txt` (`scripts/bin285.sh`, a generated 20 mm cube, MK3S profiles) shows the 3.0 CLI writing binary G-code when two things hold:

- binary G-code is off;
- the name format ends in `.bgcode`.

2.9.7 writes ASCII in that case. `bin/proj-config.txt` holds the two settings stored in the generated project.
