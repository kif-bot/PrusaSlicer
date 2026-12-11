# #792: an object value of `wipe_into_infill` of a 2.x project is dropped

Base ("before"): fork master `c15ffa8c86` with the new unit tests added.
Head ("after"): the PR branch `epic/8-792-object-part-options`, head `9abb8f46ad` on master `164688ef92`.
Master moved from `c15ffa8c86` to `164688ef92` between the two builds, with arrange and Export Config changes only. The `i792-off` control gives the same G-code amounts before and after.
2.9.7 reference: PrusaSlicer 2.9.7, built from the public tag `version_2.9.7`.
All builds are Release builds.

## Input
The input is the project attached to the upstream issue `prusa3d/PrusaSlicer#13238` (Prusa XL 5T, four cylinders, linked from #195). It is not copied here.
`scripts/make_variants.py` makes four variants, all with text G-code. In each one, "Wipe into this object" is off on object 1, the first object in the 3MF and label `0` in the G-code. The variants differ as follows:

| variant | object 1 |
|---|---|
| `i792-object` | `wipe_into_infill = 1` on the object (the #792 case) |
| `i792-part` | `wipe_into_infill = 1` on the object's part (control) |
| `i792-off` | `wipe_into_infill = 0` (control) |
| `i792-modifier` | as `i792-object`, plus a modifier over the whole part. The modifier sets only `fill_angle = 90`, so it has a region of its own, and it does not set `wipe_into_infill`. |

2.9.7 numbers the objects differently in the G-code: object 1 has label `2` there, and label `3` in `i792-modifier`.

`scripts/gcode.sh <slicer> <out>` slices them with the command line of each slicer. `scripts/tools.py` sums the extruded length per object label and tool, adding G1, G2 and G3; arc fitting is on.

## Result: object 1, extruded length per tool (mm)

| variant | 2.9.7 | 3.0 before | 3.0 after |
|---|---|---|---|
| `i792-object` | T0 327.4, **T1 274.9, T2 299.9** | T0 1108.5 (no wiping) | T0 574.5, **T1 255.1, T2 283.7** |
| `i792-part` (control) | T0 327.4, T1 274.9, T2 299.9 | T0 574.5, T1 255.1, T2 283.7 | T0 574.5, T1 255.1, T2 283.7 |
| `i792-off` (control) | T0 920.6 | T0 1108.5 | T0 1108.5 |
| `i792-modifier` | T0 324.3, **T1 274.2, T2 299.9** | T0 1124.1 (no wiping) | T0 587.3, **T1 259.1, T2 283.3** |

- **Before:** an object value of `wipe_into_infill` is lost on load. Nothing is wiped into the object, with or without a modifier.
- **After:** the object value reaches the part, and the result equals the part-level control.
  - A modifier without its own value has the value of the part, as in 2.9.7.
  - In 3.0 a modifier applies its own value of `wipe_into_infill`, which is off by default, instead of the value of the part it modifies. That is why the loader gives the parts' value to the modifier.
- **3.0 against 2.9.7:** the wipe amounts of 3.0 differ from 2.9.7 by the same amount in the part-level control. The difference comes from the purge volumes of 3.0, not from this change.
- Full tables: `before/tools.txt`, `after/tools.txt`, `ref-2.9.7/tools.txt`. Exit codes of all runs: `*/exit.txt` (all 0).

## Unit tests (`ConfigLegacyTests`)
The filter is `"Legacy 3MF object*","Legacy 3MF says*"`:
- `before/unit.txt`: 3 of 4 test cases fail on the base:
  - the parts do not get the object value;
  - the modifier does not get it;
  - there is no notice for `support_material_auto`.

  The fourth test case only lists the options, so it passes on the base too.
- `after/unit.txt`: all 4 test cases pass (139 assertions).
