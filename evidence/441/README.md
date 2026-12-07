# #441: SLA output precision tooltip states the wrong unit (`prusa3d/PrusaSlicer#15348`)

Fixed by the commit "Fix #15348: SLA: Tooltip of SLA output precision states the wrong unit"
(PR: see the issue comment).

Revisions:
- before: base `afbbc9faa5252ccfe3dad093641f729c72973958`, with only the test of the PR added.
- after: PR head `c72935714681b44629fa6e37b55dccb3a02cbac7`.

## Reproducer

1. `svg-resolution.txt`: exporting an SL1SVG archive at two values shows that the value is the
   pixel size in millimeters, which matches the "mm" unit shown next to the field.
2. New unit test `SLA output precision tooltip states the unit of the value` in
   `slic3r-domain-tests [ConfigDefs]`:
   - before: fails, because the tooltip says "in nanometers" and does not mention mm (`before/unit-tests.txt`).
   - after: passes (`after/unit-tests.txt`).

The option is used only for the SL1SVG archive (`Format/SL1_SVG.cpp`). No other option of the
FFF or SLA definitions names a unit in its tooltip that differs from its units.
