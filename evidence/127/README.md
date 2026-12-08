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
