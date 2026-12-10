# #144: With soluble support, overhangs the support does not reach are not bridged

Fixed on branch `epic/16-soluble-bridges`, head `9ba8cb2fe2` (on master `28e1fe1444`).

## Cause
`PrintObject::detect_surfaces_type` (`PrintObject.cpp`) types the part of a layer hanging over the
layer below as `stBottomBridge`. With soluble support, that is with support enabled and contact
distance 0, it typed it as `stBottom` in the **whole object**: the bottom is squished against the
soluble interface instead of bridged. Where the support does not reach the overhang, nothing is
under it, and it was printed as solid infill over air:
- support on enforcers only (an overhang without an enforcer);
- support over a blocker;
- support enforced for the first layers only (`support_material_enforce_layers`), above them.

## Fix
An overhang is `stBottom` only where the support reaches it:
- the whole overhang with automatic support (`support_material` everywhere) or in the enforced
  layers, minus the support blockers (modifier volumes and painted facets);
- plus the part over the support enforcers (modifier volumes and painted facets).

The rest of it is `stBottomBridge`. Enforcers and blockers are sliced as the support generator
slices them (`slice_support_enforcers` / `slice_support_blockers` and
`project_and_append_custom_facets`).

Known limits:
- Support from the build plate only is still treated as reaching every overhang, as on master.
- With soluble support, `PerimeterGenerator` still turns off overhang perimeters in the whole
  object. Both are proposed as follow-ups.

## Tests
`tests/fff_print/test_bridges.cpp`, "With soluble support only the overhangs reached by the
support are not bridged": a 40 x 10 mm roof on three posts over two gaps 14 mm wide, contact
distance 0. The bridge infill is measured on the first layer of the roof (z 6.2), over each gap.
- Support on enforcers only, with an enforcer under the left gap: only the right gap is bridged.
  Fails on master (no bridge at all).
- Support everywhere with a blocker under the left gap: only the left gap is bridged. Fails on
  master (no bridge at all).
- Support everywhere: neither gap is bridged (a guard, passes on master).

`test-on-master.txt` (2 assertions fail), `test-on-head.txt` (6 pass),
`bridging-tests-on-head.txt` (`[Bridging]`, 190 pass), `ctest-on-head.txt` (22 of 22 suites).

## G-code corpus
The 54 models of the E15 corpus (`../e15-corpus/`), sliced with the XL profile, `--arc-fitting
disabled --support-material-contact-distance 0` and `--support-material everywhere` or
`--support-material enforcers_only`, master against the fix (on master `03a39a4f18`, the same
change). `changed-files.txt` lists the total length per extrusion role of every changed G-code
file. `i135` and `i148` fail to slice with this profile on both.
- Support everywhere: no model changes.
- Support on enforcers only (the models have no enforcers): 41 models change, all from solid
  infill to bridge infill over the overhangs no support is under (with small shifts of the top
  solid infill above some of them). `sheets/enforcers-only.png`
  (master left, head right): `i153-Overhang` z 3.8 and `i156-Issue_9047` z 4.2.
