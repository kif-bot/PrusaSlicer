# #519: boolean options cannot be turned off on the command line

- **before:** master `618cc406db`, Linux, Release.
- **after:** branch `epic/3-519-boolean-flags` at `a745486885` (review fixes of rounds 1 and 2 included) (on master `618cc406db`), Linux, Release.

## Reproducer
`run.sh <prusa-slicer binary>` writes a 20 mm cube (`cube.stl`) and slices it in an empty home directory with the profiles `Prusa MK3 0.4`, `0.20mm QUALITY @MK3 0.4` and `Prusament PLA @MK2.5_MK3 0.4` (`gcode_comments` is 0 in them), once per spelling of the flag, and prints the `; gcode_comments` line of the G-code. Log lines are removed.

| | before | after |
|---|---|---|
| `--gcode-comments` | 1 | 1 |
| `--no-gcode-comments` | **1** | 0 |
| `--gcode-comments=false` | **1** | 0 |
| `--gcode-comments=0` | 0 | 0 |
| `--gcode-comments=true` | 1 | 1 |
| `--gcode-comments --no-gcode-comments` | **1** | 0 (the last occurrence counts) |
| `--no-gcode-comments --gcode-comments` | 1 | 1 |
| `--gcode-comments=MK4` | **0, silently** | error naming the option, exit code 105 |
| `--gcode-comments=yes` | 1 | error naming the option, exit code 105 |
| `--no-gcode-comments=false` | **1** | error naming the option (the negation takes no value), exit code 105 |
| `--gcode-comments=` (e.g. an unset variable) | **1, silently** | error naming the option, exit code 105 |
| `--gcode-comments={}` | **1, silently** | error naming the option, exit code 105 |
| `--no-gcode-comments=` | **1** | error naming the option, exit code 105 |
| `--no-gcode-comments=false --help` | help, exit code 0 | the same |
| `--help-fff` | `--gcode-comments, --no-gcode-comments` | the same |

Files: `before/cli-transcript.{txt,png}`, `after/cli-transcript.{txt,png}`.

![before](before/cli-transcript.png)
![after](after/cli-transcript.png)

## Tests
- `before/launcher-tests.txt`: `slic3r-app-launcher-tests` with the new `ReadCLITests.cpp` built on master `618cc406db`: 3 test cases fail ("CLI sets and clears a flag without a printer name", "CLI names a flag given an invalid value", "CLI reads a flag naming a printer as a boolean value"), 8 assertions.
- `after/launcher-tests.txt`: all 31 test cases pass (568 assertions), including a flag followed by other arguments, a flag after the `--` that ends a list option, and arguments looking like flags given as the value of `--output` (kept as the file name).
- `after/ctest-full.txt`: full ctest, 18/18 suites passed.
