# #96: tall object printed first in sequential mode (upstream `prusa3d/PrusaSlicer#15101`)

Before: fork `master` just before E07 S3 (`1232c88ca7`, S1 + S2 only: no collision check, no sequential arrange).
After: fork `master` `69061cd24c` (E07 S1-S5 merged). No code change was needed for #96, see the gap analysis.

Printer of every case: the configuration of the upstream project (Prusa CORE One HF0.4, `printer_model = COREONE`,
`complete_objects = 1`), from its attachment `small-tree-2.zip` (not stored here). G-code is written as text
(`--no-binary-gcode`) for the order check; nothing else is changed.

## Cases

1. **Upstream project as given** (`small-tree-2.3mf`). Bed 1: `small-tree-1` (146.4 mm tall, front left) printed
   first, `small-tree-base` (40 mm, back right) second. Bed 2: `small-tree-2` alone.
2. **The objects of the project arranged by the CLI**: the three meshes as STL files (`3mf_to_stl.py`), with the
   configuration of the project (`--save`, then `--load`), `--merge`. A loaded 3MF keeps its placement in 3.0 as in
   2.9.7, so the arrange is shown with the model files. Once with the objects of bed 1, once with all three.
3. **A tall box behind a short one** (self-made, `make_boxes.py`): a 150 mm box at Y 110-130, a 5 mm box at
   Y 60-80, tall first. Once at the given positions (`--dont-arrange`), once arranged by the CLI.

`check_gcode_order.py` (V4 of the E07 design note) splits each G-code into objects at the Z restarts and checks
every slice of the CORE One extruder/gantry model of `resources/data/printer_gantries/geometries.json` (the head
slices at 2 and 23 mm and the gantry/ceiling boxes at 33, 120 and 170 mm): no extrusion of a finished object above
a slice height may be hit by that slice while a later object is printed. It also prints the closest approach of
each slice. The polygons of the data are the zones of nozzle positions, relative to a point of an object, in which
that point is hit (the convention of the solver).

## Results

| Case | Before (`1232c88ca7`) | After (`69061cd24c`) |
|---|---|---|
| 1. Project as given | no message, exit 0; V4 OK | no message, exit 0, also with `--fail-on-sequential-collision`; V4 OK |
| 2. Bed 1 objects arranged | tree first; **V4 FAIL** (gantry boxes at 33 and 120 mm over the tree), no message | tree first, placed out of reach; V4 OK, strict exit 0 |
| 2. All three arranged | bed 1: tree + stand, **V4 FAIL**; bed 2: tree | bed 1: both trees (146.4 mm < 170 mm ceiling slice); bed 2: stand; V4 OK, strict exit 0 |
| 3. Tall box first, placed | no message, exit 0; **V4 FAIL** (5 slices) | `Warning: Extruder will crash into tall.stl while printing short.stl.`, exit 0; strict: nothing exported, exit 3; V4 FAIL (as placed by the user) |
| 3. Boxes arranged | tall first; **V4 FAIL** | short first, tall last; V4 OK |

Full output: `before/transcript.txt`, `after/transcript.txt` (log lines about D-Bus, the bed texture and the
Connect server URL are filtered out, they are unrelated).

## Finding on the upstream layout

For the layout of the upstream project (case 1), the CORE One model of 2.9.4-2.9.7 and 3.0 (identical data)
predicts **no collision**: the tree stands in front of the stand, and the gantry and ceiling boxes reach behind the
nozzle. The closest approaches in the printed G-code are 5.4 mm (head slice at 2 mm), 7.8 mm (head slice at 23 mm),
19.9 mm (gantry box at 33 mm) and 18.7 mm (box at 120 mm). 2.9.4 gave no warning for the same reason, and its
"Arrange current bed" also kept the tree first. The screenshot of the report shows the same layout. The crash that
the reporter saw on the printer is therefore not explained by the gantry model; whether the CORE One model is
accurate (or needs a margin) is a question for the printer data, not for the code (see the PR/thread report).

## Reproduce

```
# in a directory with small-tree-2.3mf, geometries.json and the scripts of scripts/
./run_all.sh <build dir of 1232c88ca7> before
STRICT=--fail-on-sequential-collision ./run_all.sh <build dir of 69061cd24c> after
```

The CLI binary is `<build dir>/src/slic3r-app-launcher/slic3r-app-launcher`; it finds its resources in
`<build dir>/src/resources` (a link to the `resources` of the source tree in a build tree).
