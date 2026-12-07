# Evidence for #80 (epic #460): CLI renders G-code thumbnails without a stored preview

All runs are headless on Linux (Ubuntu 26.04, Mesa llvmpipe), Release builds, and use the Prusa CORE One profile.

- **Before:** master `afbbc9faa5`. Master moved to `f4235160ee` before the PRs, but none of those commits touch the CLI thumbnail path. The stack was rebased on `f4235160ee`.
- **After:** S2 head `ba9566d62a` on master `f4235160ee`.

The scripts are in `scripts/`. The thumbnails were extracted from the G-code with `scripts/extract_thumbs.py`.

## Before (master)
- `before/cli-runs-summary.txt`: an STL and a 3MF without a stored preview, sliced by the CLI with `--thumbnails=16x16/QOI,313x173/PNG,440x240/PNG`. Both give **0 thumbnail blocks** (exit 0).
- `before/multibed-summary.txt` and `before/multibed/`: two-bed projects.
  - The project without a stored preview gives 0 thumbnail blocks for each bed.
  - The project with a stored preview (a red 32x32 image) gives both beds **the same stored preview**, scaled up.

## After (this PR)
- `after/cli-runs-summary.txt` and `after/cli-runs/`: the same runs give **3 rendered thumbnail blocks** each.
- `after/no-context-warning.txt` and the `stl-no-gl` row of the summary: with no EGL driver (glvnd pointed at an empty vendor directory), the CLI prints the warning, exports the G-code without thumbnails and exits 0.
- `after/multibed-summary.txt` and `after/multibed/`: each bed of both projects is rendered on its own, and the two beds hold boxes of different heights. With a context, the stored preview is not used, as in the desktop app.
- **Desktop app vs CLI, same project.** The desktop app runs under Xvfb and exports through its in-app test server (`scripts/gui_export.sh`). The CLI slices the same 3MF. Per-channel differences of the decoded RGBA images (`scripts/compare.py`):
  - `after/gui-vs-cli-small-box/` (30x20x15 mm box): QOI 16x16 identical; PNG 313x173 max 4/255 on 0.02% of pixels; PNG 440x240 max 1/255 on 0.01% of pixels.
  - `after/gui-vs-cli-large-box/` (201.5x171.5x10.5 mm box, so the bed model frame is in view): QOI 16x16 identical; PNG 313x173 max 1/255; PNG 440x240 identical.
  - `after/gui-vs-cli-large-box-without-bed-model-fix/`: the same comparison before the scene loaded the bed model with the texture resolver. About 6.5% of the pixels differ by more than 32/255, because the CLI did not render the bed model frame. That is why S2 renders it.
- **Test runs**, `ctest` of the reviewed heads on master `3d56913680` (S1 `0e94bf0877`, S2 `8f8417d973`; fresh build directories, then incremental for the review fixes):
  - With the context required (`SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`): `after/s1-ctest-summary.txt` and `after/s2-ctest-summary.txt`, 22/22 each.
  - With no EGL driver: `after/s1-ctest-noegl-summary.txt` and `after/s2-ctest-noegl-summary.txt`, all pass; the no-shaders entry and the tests that need a context are skipped.
- **Review fixes after the image runs.** The images and CLI runs above were made with S2 head `ba9566d62a`. The later review fixes do not change the rendering of these projects: they require OpenGL 3.3 (llvmpipe gives 4.6), fail the context on a failed shader, fall back to the default plate for a bed texture that cannot be loaded, release the settings listener, keep the ambient occlusion targets at least one pixel, and fail the load of a corrupt PNG or of an SVG without a size. Their CLI tests are in the S2 test summary.

## Platforms
- **Linux:** EGL surfaceless (the runs above). The EGL pbuffer fallback was checked under Xvfb with surfaceless disabled in a scratch build. It fails cleanly without a display.
- **Windows:** the WGL backend compiles warning-free with a MinGW cross compiler (`-Wall -Wextra`). The rest of the Windows build was not built, and nothing was run.
- **macOS: not compiled.** No SDK was available and the fork CI does not run. The CGL backend needs a macOS build.
