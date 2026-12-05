# #83 - review round 3: remaining write failures that were reported as success

Follow-up to the second review of the PR for epic #3 (#446). Base of this round: 10277e70bb (the reviewed head). PR head after this round: 58101a5cec.

## Fixes
| commit | subject | review finding |
|---|---|---|
| 4d8bba842c | admesh: Report a failure to write the exported OBJ file | blocking: OBJ writer ignored `fprintf`/`fclose` |
| d096084f84 | CLI: Do not generate a preset cache without its footprint | blocking: cache without footprint reported as success |
| 15b7cb1696 | CLI: Report a failure to write the saved configuration | should fix: `--save` ignored write/close failures |
| d54bc6d3ca | Tests: STL: Use UTF-8 aware file access in the test helpers | should fix: narrow path APIs in the STL test helpers |
| 33d4a77b93 | ResultExport: Report a failure to flush the exported G-code | found by the write-path sweep |
| 829506367e | CLI: Fail when the slicing result cannot be prepared for export | found by the write-path sweep (the CLI never returned) |
| b5fc10aba9 | Lua: Report a failure to write the files of the plugin commands | found by the write-path sweep |
| 58101a5cec | MiniZWrapper: Report a failure to close a written ZIP archive | found by the write-path sweep |

## Environment
- before: 10277e70bb with the new tests of this round added (`src/slic3r-shared/CMakeLists.txt` registers the two new test files), Linux x86_64, Release build, unprivileged user
- after: 58101a5cec, same build configuration
- `prusa-slicer` in the transcripts is the launcher binary of the build (`src/slic3r-app-launcher/slic3r-app-launcher`).
- Log lines are filtered out of the CLI transcripts; the program output and the exit code are unchanged. Paths are shown relative to the scratch directory of the reproducer.

## How to reproduce
```sh
cd reproducer
./run-cli-r3.sh <path to the launcher binary> ../before/cli.txt   # or ../after/cli.txt
./run-tests-r3.sh <build dir>                                      # new unit tests, one line per test
```
The write failures after a successful open use `/dev/full` (Linux): every write into it fails with ENOSPC. The preset cache scenario puts a symbolic link pointing to itself into an unused folder of the user presets, which makes hashing the preset folders fail for any user. The G-code scenario points `TMPDIR` to a folder without write permission (run it as an unprivileged user).

## Result: command line
| scenario | before | after |
|---|---|---|
| `--export-obj -o` a symbolic link to `/dev/full` | 0, "File exported" | 1, "File export ... failed" |
| `--generate-preset-cache` with a self-referencing symbolic link in an unused user preset folder | 0, cache written without its footprint | 1, no cache file |
| `--save` into a symbolic link to `/dev/full` | 0 | 1 |
| `--export-gcode` with a temporary folder that cannot be written | does not return (killed after 120 s) | 1, "Failed to export the slicing result: ..." |
| `plugin keygen -p /dev/full` | 0, "Public key written" | 127, "Cannot write file" |
| `--export-3mf -o` a symbolic link to `/dev/full` (sweep check, no change needed) | 1 | 1 |
| controls: OBJ export, cache generation, `--save`, key generation, slicing | 0 | 0 |

![CLI before/after](cli-before-after.png)

Transcripts: `before/cli.txt`, `after/cli.txt`.

## Result: unit tests
All new tests fail on 10277e70bb and pass on 58101a5cec; the controls pass on both. The CLI test of the export preparation does not return on 10277e70bb and was killed by the time limit. Full `ctest` on 58101a5cec: 15/15 suites passed (`after/ctest.txt`).

The STL test helper change (Unicode aware file access) only matters on Windows, where narrow paths use the active code page; on Linux the `[stl]` tests pass before and after, and no test of this repository can fail on Linux for that finding.

![tests before/after](tests-before-after.png)

Details: `before/tests.txt`, `after/tests.txt`.
