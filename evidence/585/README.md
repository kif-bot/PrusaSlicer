# Evidence for #585 (PR from branch `epic/3-585-prefix-warning`)

- **after:** branch `epic/3-585-prefix-warning` at `a8c3928bbd` (one commit on master `1232c88ca7`), Linux, Release, fresh build.
  - The end-to-end sections and the fast CLI tests ran at `d9f17c04a3`. The head differs from it only in `ReadCLITests.cpp`, which checks the help: the first run failed on a line break of the wrapped help. The unit tests, the launcher tests and the full ctest ran at the head.
- **before:** the sources of master, with the new end-to-end test sections of `CLIMultiBedTests.cpp` (the unit tests use the new function and are not built before).

## Reproducer
A project with two printers, objects only on one of them. A value names the other printer, and the printer holding the objects gets no value of the option:
- `profile-warning-test.txt`: profiles given only for the empty printer;
- `config-warning-test.txt`: `--start-gcode "<empty printer>:..."`.

| | before | after |
|---|---|---|
| profile options | value used, **no message** (3 failed assertions; the captured error output is empty) | value used, warning per option, exit code 0 (47 assertions pass) |
| configuration option | value used, **no message** (2 failed assertions) | value used, warning, exit code 0; no warning with a leading colon (42 assertions pass) |

## Other results (after)
- `unit-tests.txt`: the two new unit test cases, 24 assertions, including the exact warning text.
- `cli-fast-tests.txt`: `[cli]` without `[timeout]`, 40 test cases.
- `launcher-tests.txt`: 32 test cases, including the help check.
- `help.txt`: the `--help` texts with the recommendation of `":<value>"` / `":<profile>"`.
- `ctest-full.txt`: 19/19 suites.
