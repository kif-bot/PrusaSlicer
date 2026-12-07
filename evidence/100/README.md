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
changes no behaviour; run before the rebase on master 0c6aaad790, which changes
nothing of this). Every print is exported without any message, and the
option does not exist (CLI11 validation error, exit code 109).

## After
`after/cli.txt`: the PR head e31aa410dd (on S2 04ddfd1aa5, S1 f1a6dabf1e, master
b378fa7629). The two colliding prints report
`Warning: Extruder will crash into <first> while printing <second>.` and are
exported with exit code 0; with `--fail-on-sequential-collision` nothing is
exported and the exit code is 3 ("Nothing was exported because of the
sequential printing check"). The prints without collision are exported
without a warning.

`after/ctest.txt`: the full ctest of that head, 19 of 19 passed (the build
directory was first built fresh on master 0c6aaad790; the rebase on b378fa7629
changes no build file).

The multi-bed cases (a collision on the second bed: `Warning: Bed 2: ...`; with
the option neither bed is exported, also when the output file of the second
bed cannot be created, both beds are named into one file, or the output path
cannot be inspected) are covered by `CLISequentialTests` in the
same ctest run.

## Merge result
`after/cli-merge-result.txt` and `after/ctest-merge-result.txt`: the merge of the PR head
e31aa410dd into master 1232c88ca7, built in a fresh build directory before the merge (same tree
as the merge commit 4c89c0940d). Configure and build OK, `[SequentialPrint]` 7 cases / 300
assertions, CLI `[sequential]` 6 cases / 113 assertions, full ctest 19 of 19, and the same
transcript as above. `cli-before-after.png` shows `before/cli.txt` next to it.
