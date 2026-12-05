# #83 - review round 2: remaining failures that exited with 0

Follow-up to the first review of the PR for epic #3. Fixed by commits "CLI: Fail to slice when no input was loaded", "STL: Report a failure to write the exported file", "CLI: Report a failure to write the preset cache" and "CLI: Report a failure to write the configuration schema" (10277e70bb is the PR head).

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
The write failure after a successful open uses `/dev/full` (Linux): every write into it fails with ENOSPC.

## Result
| scenario | before | after |
|---|---|---|
| `--export-gcode` without an input file | 0 | 1 |
| `--export-gcode` with an input file that cannot be loaded | 0 | 1 |
| `--export-stl -o` a symbolic link to `/dev/full` (claimed "File exported") | 0 | 1 |
| `--generate-preset-cache` with a directory in place of the cache file (claimed "Preset cache generated") | 0 | 1 |
| `--export-config-schema` into a missing folder (no file written) | 0 | 1 |
| `--export-config-schema` (control) | 0 | 0 |
| successful slicing (control) | 0 | 0 |

![CLI before/after](cli-before-after.png)

Unit tests: the new CLI tests fail on 1242d23ef1 (exit code 0 instead of 1) and the new STL export test fails there (`store_stl()` into `/dev/full` returned true); all pass on the PR head - `before/tests.txt`, `after/tests.txt`. The new test of `serialize_bundle()` uses its new return value and therefore cannot be compiled on 1242d23ef1; the same failure is covered there by the CLI test of `--generate-preset-cache`.

![tests before/after](tests-before-after.png)
