# Evidence for #585 (PR from branch `epic/3-585-prefix-warning`)

- **after:** branch `epic/3-585-prefix-warning` at `38fdd20785` (one commit on master `1232c88ca7`; the head `344ce21abc` has the same tree, with the commit message corrected after review round 2), Linux, Release, fresh build.
  - Everything in `after/` ran at the head (after review round 1), except `launcher-tests.txt` and `help.txt`, which ran at `a8c3928bbd`; round 1 changed neither the launcher nor its tests.
- **before:** the sources of master, with the new end-to-end test sections of `CLIMultiBedTests.cpp` as of `a8c3928bbd` (the unit tests use the new function and are not built before).

## Reproducer
A project with two printers, objects only on one of them. A value names the other printer, and the printer holding the objects gets no value of the option:
- `profile-warning-test.txt`: profiles given only for the empty printer;
- `config-warning-test.txt`: `--start-gcode "<empty printer>:..."`.

| | before | after |
|---|---|---|
| profile options | value used, **no message** (4 failed assertions; the captured error output is empty) | value used, warning per option, exit code 0 (47 assertions pass) |
| configuration option | value used, **no message** (2 failed assertions) | value used, one warning, exit code 0; no warning with a leading colon (43 assertions pass) |

## Other results (after)
- `unit-tests.txt`: the two new unit test cases, 32 assertions, including the exact warning text and one warning per offending value.
- `cli-fast-tests.txt`: `[cli]` without `[timeout]`, 40 test cases (361 assertions).
- `launcher-tests.txt`: 32 test cases, including the help check.
- `help.txt`: the `--help` texts with the recommendation of `":<value>"` / `":<profile>"`.
- `ctest-full.txt`: 19/19 suites.
