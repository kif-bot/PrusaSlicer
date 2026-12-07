# #508: --material-profile and --tool-print-profile take the following input files as profiles

- **before:** master `0c6aaad790`, Linux, Release.
- **after:** branch `epic/3-508-profile-arguments` at `94f62ad309` (three commits on master `0c6aaad790`), Linux, Release; a fresh build of `e5634274a2`, then an incremental build of `94f62ad309` (only launcher files changed).

## Reproducer
`run.sh <prusa-slicer binary>` writes a 20 mm cube (`cube.stl`) and slices it in an empty home directory with the profiles `Prusa MK3 0.4` and `0.20mm QUALITY @MK3 0.4` and a material given by `--material-profile` in several spellings, then prints the `; filament_type` line of the G-code. Log lines are removed.

| | before | after |
|---|---|---|
| `--material-profile "Prusament PLA @MK2.5_MK3 0.4" cube.stl` | **`Cannot slice empty projects.`**, exit code 1 (cube.stl read as a second material) | sliced, `filament_type = PLA` |
| `--material-profile "Prusament PLA @MK2.5_MK3 0.4" "Prusament PETG @MK2.5_MK3 0.4" cube.stl` | `Cannot slice empty projects.` | `No such file: Prusament PETG @MK2.5_MK3 0.4` (the behaviour change: one argument per occurrence) |
| `cube.stl --material-profile "Prusament PLA @MK2.5_MK3 0.4"` | sliced | sliced |
| `--material-profile="Prusament PLA @MK2.5_MK3 0.4" cube.stl` | **`Cannot slice empty projects.`** (also with `=`) | sliced |
| `--material-profile "[Prusament PLA @MK2.5_MK3 0.4]" cube.stl` | **`Cannot slice empty projects.`** | sliced (a list in brackets is still read) |
| `--material-profile "[]" cube.stl --gcode-comments` | **`Material profile 'cube.stl' wasn't found.`** (the empty list took the next argument) | `Material profile '' wasn't found.`: `cube.stl` stays an input file |
| `--material-profile "[Prusament PLA @MK2.5_MK3 0.4, ]" cube.stl` | **`Cannot slice empty projects.`** | sliced (empty items of a list in brackets are dropped, as before) |
| `--help` | | says that the option takes one argument, several profiles separated by commas, the following arguments are input files |

Files: `before/cli-transcript.{txt,png}`, `after/cli-transcript.{txt,png}`.

![before](before/cli-transcript.png)
![after](after/cli-transcript.png)

## Tests
- `before/launcher-tests.txt`: `slic3r-app-launcher-tests` with the `ReadCLITests.cpp` of the head built on master `0c6aaad790`: 1 of 32 test cases fails, 6 assertions in two sections. "A list option takes one argument, the following arguments are input files": `model.stl` and `project.3mf` read as profiles, no input file. "An empty list in brackets takes no further argument": `--tool-print-profile=[]` and `model.stl` read as a material.
- `after/launcher-tests.txt`: complete output of the head, all 32 test cases pass (589 assertions).
- `after/ctest-full.txt`: full ctest of the same fresh build, 18/18 suites passed.

Paths of the build directory are removed from the logs.
