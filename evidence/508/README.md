# #508: --material-profile and --tool-print-profile take the following input files as profiles

- **before:** master `0c6aaad790`, Linux, Release.
- **after:** branch `epic/3-508-profile-arguments` at `76380601e7` (on master `0c6aaad790`), Linux, Release, a fresh build.

## Reproducer
`run.sh <prusa-slicer binary>` writes a 20 mm cube (`cube.stl`) and slices it in an empty home directory with the profiles `Prusa MK3 0.4` and `0.20mm QUALITY @MK3 0.4` and a material given by `--material-profile` in several spellings, then prints the `; filament_type` line of the G-code. Log lines are removed.

| | before | after |
|---|---|---|
| `--material-profile "Prusament PLA @MK2.5_MK3 0.4" cube.stl` | **`Cannot slice empty projects.`**, exit code 1 (cube.stl read as a second material) | sliced, `filament_type = PLA` |
| `--material-profile "Prusament PLA @MK2.5_MK3 0.4" "Prusament PETG @MK2.5_MK3 0.4" cube.stl` | `Cannot slice empty projects.` | `No such file: Prusament PETG @MK2.5_MK3 0.4` (the behaviour change: one argument per occurrence) |
| `cube.stl --material-profile "Prusament PLA @MK2.5_MK3 0.4"` | sliced | sliced |
| `--material-profile="Prusament PLA @MK2.5_MK3 0.4" cube.stl` | **`Cannot slice empty projects.`** (also with `=`) | sliced |
| `--material-profile "[Prusament PLA @MK2.5_MK3 0.4]" cube.stl` | **`Cannot slice empty projects.`** | sliced (the bracketed list is still expanded) |
| `--help` | | says that the option takes one argument, profiles separated by commas, the following arguments are input files |

Files: `before/cli-transcript.{txt,png}`, `after/cli-transcript.{txt,png}`.

![before](before/cli-transcript.png)
![after](after/cli-transcript.png)

## Tests
- `before/launcher-tests.txt`: `slic3r-app-launcher-tests` with the new `ReadCLITests.cpp` built on master `0c6aaad790`: the section "A list option takes one argument, the following arguments are input files" fails (3 assertions: `model.stl` and `project.3mf` read as profiles, no input file).
- `after/launcher-tests.txt`: all 32 test cases pass (584 assertions).
- `after/ctest-full.txt`: full ctest of a fresh build, 18/18 suites passed.
