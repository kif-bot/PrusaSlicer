# #130: Spiral vase de-retracts more than it retracts with wipe

This is the defect part of #130 only. The product decision of #130 (when a vase layer retracts at
its layer change) is a separate change.

## Result
Reproduced on master `5119c68ae8` and fixed. With *Spiral vase* and *Wipe while retracting* on, the
retraction at the layer change of a vase layer wipes. The spiral vase post-processing then drops
the wipe moves, which travel without extruding, and their negative E with them. The de-retraction
still pushes the whole retracted length, so every vase layer over-extruded by the share of the
retraction done by the wipe: 0.16 mm per layer with 0.8 mm retraction and 80 % before wipe.

The fix does not wipe at the layer change of a spiral vase layer, so the whole length is retracted
with E.

## Reproducer
`tests/fff_print/test_shells.cpp`, "Spiral vase de-retracts what is retracted at a layer change with
wipe". On master it fails 66 of 68 assertions (the de-retraction is 1.0 mm instead of 0.5 mm in the
test). With the fix it passes, and so do the other `[shells]` tests.

## G-code corpus
`corpus3.sh` builds three states and slices the E14 corpus of `evidence/127` with each of them. Its
header lists the inputs and how to get them. The recorded run built the same sources as the
commits the script names (`df0327b8f0` and `adf683c289` differ from the run's `4af982a01e` and
`9bec508007` only in a test tag). This corpus is wipe-path evidence of that revision of #127; the
later commits of #663 only change the template writeback and the tests.
- `base`: master `5119c68ae8`;
- `130`: this fix;
- `head`: this fix plus the fix of #127, which is stacked on it.

The corpus has three more vase variants of the #130 profile (0.8 mm retraction, 80 % before wipe,
wipe on): an extra length of 0.2 mm (`vase-extra`), of -0.1 mm (`vase-extra-neg`), and 0 % before
wipe with an extra of 0.2 mm (`vase-wipe0-extra`).

`ebal.py` sums, per tool, the retracted E (every move with a negative E) and the de-retracted E (moves
with only E). `balance.txt` has the result per state. The start G-code alone gives a net of -2.8 mm,
which is what a balanced print shows (`bottle130-xl`, `acp126-xl`).

| G-code | base net | `130` net | expected |
|---|---|---|---|
| `vase-len` | +196.72 | -2.80 | -2.80 |
| `vase-extra` (+0.2 mm × 1520) | +500.52 | +301.00 | +301.20 |
| `vase-extra-neg` (-0.1 mm × 1520) | +44.82 | -154.70 | -154.80 |
| `vase-wipe0-extra` | +995.96 | +247.60 | +301.20, reached with #127 (`head`: +301.00) |

The remaining 0.1–0.2 mm difference comes from the first layers, which are not vase layers.

`corpus-summary.txt` lists the changed lines between the states. The #130 fix changes only the vase
G-codes. `vase-len-base-130.diff` shows the change: at each vase layer change, the partial retraction
`G1 E-.64` and the dropped wipe become one `G1 E-.8`.

## #127, stacked on this fix
`toolchange-balance.txt` checks the per-tool balance at tool changes for the two-tool run, with
0 % before wipe, 0.2 mm extra and 0.3 mm tool change extra:
- On master, 1086 of the 1242 tool change de-retractions lose the tool change extra after a wipe
  (`G1 E20`). Only the 156 without a wipe get it (`G1 E20.3`).
- With #127, 1241 get it. The one left is the first use of the tool after the start G-code, which
  is not a slicer retraction.
- All other de-retractions get the 0.2 mm extra (`G1 E1` for a 0.8 mm retraction).
