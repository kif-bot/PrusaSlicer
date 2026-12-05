# #81 - review round 2: part count independent of the facet winding

Follow-up to the first review of the PR for epic #3: the part count of the first fix depended on the facet winding (a Moebius strip with one reversed triangle was reported as 3 parts), and it used a neighbor index built in parallel with a data race. Fixed by commit "Fix #13212: STL: Count the parts independently of the facet winding" (10277e70bb is the PR head).

## Environment
- before: branch `epic/3-cli-exit-codes` at 1242d23ef1 (the reviewed PR head) with the new tests added, Linux x86_64, Release build
- after: branch `epic/3-cli-exit-codes` at 10277e70bb, same build configuration
- `prusa-slicer` in the transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`).
- Log lines (timestamps, D-Bus warnings of the headless machine) are filtered out of the transcripts; the program output and the exit code are unchanged.

## How to reproduce
```sh
cd <a scratch directory with reproducer/*>
./run-cli-r2.sh <path to the launcher binary> before   # or after; generates the models with gen_models_r2.py
./run-tests-r2.sh <build dir> <source dir> before      # unit tests (sources from the PR)
```
Models (generated, public domain) are in `models/`: `moebius_reversed12.stl` is the Moebius strip of `../models/moebius.stl` with the winding of triangle 12 (zero-based) reversed, `moebius_reversed12_and_cube_with_sliver.stl` adds a separate, damaged cube 100 mm away.

## Result
| model | before | after |
|---|---|---|
| Moebius strip with triangle 12 reversed (1 connected surface) | 3 parts | 1 part |
| the same strip and a separate cube with a sliver | 4 parts | 2 parts |
| Moebius strip (unchanged) | 1 part | 1 part |
| cube (control) | 1 part | 1 part |

![CLI before/after](cli-before-after.png)

Unit test `slic3r-shared-tests "STL import counts the parts independently of the facet winding"`: fails on 1242d23ef1 (3 == 1, 4 == 2), passes on the PR head - `before/stl-tests.txt`, `after/stl-tests.txt`.

![tests before/after](tests-before-after.png)

The data race is fixed by construction: the STL import counts the parts with a sequential traversal of the neighbor index that admesh builds during the repair, and no longer uses the parallel neighbor index. A race is not reliably reproducible in a test; the full test suite passes on the PR head.
