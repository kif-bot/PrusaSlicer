# #100 Sequential printing collision check: evidence

Also closes #550 (the check was not implemented).

## Reproducer
`transcript.sh <slicer binary>` writes small box STL files and slices them with
the MK3 profiles, `--complete-objects`, `--merge` and `--dont-arrange` (the boxes
keep the positions of their STL files):

- two 20 x 20 x 10 mm boxes 1 mm apart: the nozzle hits the first box while the
  second one is printed;
- the same with `--fail-on-sequential-collision`;
- a 40 mm tall box printed before a 5 mm low box that is 10 to 30 mm in front of
  it: the X axis of the MK3 hits the tall box while the low one is printed;
- the same boxes in the other order (no collision);
- two boxes far apart with `--fail-on-sequential-collision` (no collision);
- the help of the new option.

## Before
`before/cli.txt`: the base of the PR (master with the solver build of S1, which
changes no behaviour). Every print is exported without any message, and the
option does not exist (CLI11 validation error, exit code 109).

## After
`after/cli.txt`: the PR head. The two colliding prints report
`Warning: Extruder will crash into <first> while printing <second>.` and are
exported with exit code 0; with `--fail-on-sequential-collision` nothing is
exported and the exit code is 3. The prints without collision are exported
without a warning.

`after/ctest.txt`: the full ctest of the PR head, 19 of 19 passed.
