# #127: The de-retraction extra length is lost with wipe

## Result
Reproduced on master `fb466bc867` and fixed. With *Wipe while retracting* on and *Retract amount
before wipe* 0 %, the wipe does the whole retraction with moves, and no retraction call sets the
extra length, so the de-retraction pushes only the retracted length (1.0 instead of 1.2 mm in the
test). With 50 % before wipe the first, partial retraction set it, so that case already worked.

## Reproducer
`tests/fff_print/test_retraction.cpp`, "The extra length is de-retracted after a wipe" (0 % and 50 %
before wipe, 1 mm retraction, 0.2 mm extra):
- `127-before.txt`: master, 194 failed assertions, all of the 0 % case.
- `127-after.txt`: with the fix, all retraction tests pass.

## G-code corpus (master vs fix)
`corpus.sh` slices two models on the XL profile with the defaults, with wipe 0 % / 50 % before wipe and
0.2 mm extra, with two tools and 0.3 mm extra for tool changes, plus the project of #128 and a vase
print. `corpus-summary.txt` counts the changed lines; 4 changed lines are the two timestamps of the
G-code. Only the runs with 0 % before wipe and an extra length change: their de-retractions after a
wipe are 0.2 mm longer (`G1 E.8` becomes `G1 E1`, `corpus-acp126-wipe0-extra.diff`), and the `M73`
progress lines move with the slightly different time estimate.

## Review round 1
- A negative extra length (the option accepts one) made the export abort with the first version of
  the fix. The test now also runs with -0.1 mm, which fails on master and passes with the fix.
- The fix is now stacked on the #130 wipe fix, so that a spiral vase does not over-extrude more.
- The three-state corpus in `evidence/130` covers a vase with wipe and an extra length, and the
  per-tool balance at tool changes (`toolchange-balance.txt`).

## Review round 2
Head `5e60a35b6f` (two commits) on master `9aad4e85e6`, which includes #669 (the #130 wipe fix).

- Finding: a custom G-code template that reports a retraction by changing only `e_retracted`
  aborted the export after a full wipe with a negative extra length ("Custom G-code reports
  negative z_restart_extra"). The second commit validates only the values the template changed.
  New test: "A layer change template which reports a retraction keeps the extra length of a wipe".
  On the previous head `adf683c289` the slice throws; on the head it passes, and the G-code after
  the template is `G1 E-0.2 F1500` ... `G1 E1.1` (1.0 retracted by the wipe, 0.2 by the template,
  -0.1 extra).
- Fresh build directory of the head on master `9aad4e85e6`, full ctest: 22/22 suites. The three
  tests of #127 and #130 pass (792, 68 and 68 assertions).
- On master `5119c68ae8` with the new test of the first commit, the 0 % before wipe cases fail
  (388 assertions, e.g. `1.0 == Approx(1.2)`); `127-before.txt` is the earlier run of the
  positive case only.

## Review round 3
Head `fa53a91300` (three commits) on master `9aad4e85e6`. A fresh build directory, full ctest:
22/22 suites.

- Finding: after a full wipe, a `before_layer_gcode` template that sets `e_restart_extra` lost
  its extra priming. This is the contract of `Extruder::retract()`, which the head now follows
  in every case. A retraction of the slicer after the template sets the configured extra length.
  Master does the same without a wipe and with a partial wipe, and differs only after a full
  wipe, which did not retract through `Extruder::retract()`. The third commit keeps the extra
  length of the slicer when a template reports only a retraction. The new test "A retraction of
  the slicer after a template sets the configured extra length, with or without wipe" pins that
  contract.
- The test outputs of the exact revisions, with the tests of the head in each:

| file | revision | "The extra length is de-retracted after a wipe" | "A layer change template which reports a retraction keeps the extra length of a wipe" | "A retraction of the slicer after a template sets the configured extra length, with or without wipe" |
|---|---|---|---|---|
| `tests-r3-head.txt` | head `fa53a91300` | pass (792) | pass (68) | pass (136) |
| `tests-r3-first.txt` | first commit `9959f1021c` | pass (792) | fails: slicing exception | pass (136) |
| `tests-r3-master.txt` | master `9aad4e85e6` | 388 of 792 fail | fails: slicing exception | 63 of 136 fail, all with wipe (`1.3 == Approx(1.0)`: the template's 0.3 kept) |

The full Catch2 output of master is about 4100 lines; `tests-r3-master.txt` keeps the summary
lines and the first failure of each test case.

### Corpus inputs
`corpus.sh <build-dir> <out-dir>` reads, next to itself:
- `acp126.stl` and `bottle130.stl`: the models of #126 and #130, converted from the reporters'
  3MF files with `evidence/126/tostl.py`;
- `holder128.3mf`: the project of #128 as attached by the reporter;
- `vase-len.json`: the #130 reporter's project saved with `--save` to JSON (0.8 mm retraction,
  80 % before wipe, wipe on, spiral vase).

Besides the de-retraction lengths and the `M73` progress lines, `corpus-acp126-wipe0-extra.diff`
also shows the lines that follow from them: the filament used (length, volume, weight, cost)
in the statistics comments, the estimated times of the normal and silent mode, and the ids in
the G-code metadata block.

The three-state corpus with the per-tool balance is in `evidence/130`.
