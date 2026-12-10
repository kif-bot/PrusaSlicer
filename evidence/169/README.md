# #169: a solid infill angle separate from the fill angle

Commit under test: `c8f855df47` (branch `epic/169-solid-fill-angle`, on master `71cfa586e8`). Round 1 was `669e2cec67`; the round 2 changes are listed under "Round 2".
Owner decision (E18): B, a separate solid infill angle. It follows the fill angle unless it is set, it can be set per region and modifier, and a missing value in a 2.x import means "same as the fill angle".

## Setting
`solid_fill_angle` is an optional integer. When it is not set (the default, and for every 2.x import), the solid infill uses `fill_angle` exactly as before. When it is set, it is the base angle of the internal solid, top and bottom solid infill, cross-hatched by 90° on every other layer as before. Two things keep using what they rest on:
- the sparse infill, the ironing, and a bridge over sparse infill (laid across the sparse infill) follow the fill angle;
- a solid layer resting on a bridge is laid across the bridge.

## Tests
| Build | Runs | Result |
|---|---|---|
| master `03a39a4f18` + the new tests | 3 | the slicing test, the legacy import test and the 3MF round-trip test fail 3/3 (the setting does not exist) — `test-master.txt` |
| fix (on `71cfa586e8`), slicing test "Solid infill is laid at the solid infill angle, sparse infill and ironing at the fill angle" | 3 | passes 3/3 (68 assertions) — `test-head.txt` |
| fix, GUI unit test "An optional value that is not set is shown with the text of its definition" | 3 | passes 3/3 (4 assertions) — `unit-gui-head.txt` |
| fix, full ctest | 1 | 22/22 — `ctest-head.txt` |

The slicing test slices a 20 mm cube with sparse rectilinear infill and ironing. It sets the solid infill angle to 75° (fill angle 30°) on the print, and again on a modifier around the cube. Then it compares the dominant direction of every layer and role with cubes sliced with fill angles of 30° and 75° only.

## Corpus (fix vs master, same base)
`scripts/corpus.sh` slices the E18 projects of `evidence/18` and two test models, with the solid infill angle not set. G-code compared without the header timestamp/id lines:

| Project | master run 1 vs run 2 | master vs fix |
|---|---|---|
| i168, i169, i170-vlh-range | identical | identical |
| overhang, fill angle 30° | identical | identical |
| upside-down A, fill angle 30°, ironing | identical | identical |
| i171, i172 (adaptive cubic modifiers) | differ (#778) | differ in move order only: 0 of 750 and 0 of 180 layers differ in their extrusions (`difflayers.py` of `evidence/171`) |

i171 and i172 vary between two slices of the same master build: only the order of the infill moves changes, and every layer has the same geometry. That is #778, so these two cannot be compared byte by byte here.

## Setting the angle
`scripts/dirs.py` lists the dominant direction per layer and role (`directions/`). The tables below show the solid layers.

**The #169 project** (the modifier sets the fill angle to 90°) sliced with the solid infill angle set to 45°: the bottom solid layers run at 45°/135° while the sparse infill stays at 90°/0° (113 of 113 layers unchanged). That is the behaviour #169 asks for. Near the top, the bridge over the sparse infill and the solid layers resting on it keep their directions.

| z | role | not set | 45° |
|---|---|---|---|
| 0.2 | Solid infill | 90 | 45 |
| 0.45 | Solid infill | 0 | 135 |
| 0.7 | Solid infill | 90 | 45 |
| 29.2 | Bridge infill | 135 | 135 |
| 29.45–29.95 | Solid, top solid | 45, 45, 135 | 45, 45, 135 |

**The upside-down A** with fill angle 30°, ironing, and the solid infill angle set to 75°:
- Bottom and top solid layers turn from 30°/120° to 75°/165°.
- Sparse infill (161 layers), bridges (5) and ironing (3) are unchanged.
- The solid layers resting on a bridge (6.8, 23.2, 33.2 mm) keep the direction across the bridge.
- The next layer up uses the solid infill angle.
- At 19.2 and 30.2 mm the solid direction follows the rule of the layer above a bridge: 75° + 90° crosses the 0° bridge at less than 60°, so it is laid across the bridge at 90°.
- The solid infill on the layer just below each bridge (6.4, 22.8, 32.8 mm) runs at 0° in both slices. That matches neither angle, so it is unchanged.

## Round 2
Changes after the first review:
- The override row of an object, modifier or height range has a toggle in front of the field of an optional value. On sets the value in the field, off clears the override back to unset ("Fill angle"). Before, an override of the solid infill angle could not be set from the object panel at all: the field stayed disabled.
- New slicing test "A solid infill angle cleared on an object or a height range follows the fill angle": the print sets the solid infill angle to 75° and the fill angle to 30°; an object override and a height range override clear it, and the solid, top and bottom solid infill there must follow 30°. It needs the setting, so it cannot build on master.

| Build | Runs | Result |
|---|---|---|
| `c8f855df47`, both slicing tests | 3 | pass 3/3 (80 assertions in 2 test cases) — `test-head-r2.txt` |
| `c8f855df47`, GUI unit test | 3 | passes 3/3 (4 assertions) — `unit-gui-head-r2.txt` |
| `c8f855df47`, full ctest | 1 | 22/22 — `ctest-head-r2.txt` |

The toggle in the object panel, in order:
1. `png/override-1-unset.png`: the solid infill angle added as an object override; the toggle is off and the field reads "Fill angle".
2. `png/override-2-on.png`: toggle on; the field and the list show 0°.
3. `png/override-3-typed-75.png`: 75 typed in the field; the list shows 75°.
4. `png/override-4-off.png`: toggle off; the field and the list read "Fill angle" again.

## GUI
- `png/field-unset.png`: the override field of the solid infill angle on an object, not set. It shows "Fill angle" in italics.
- `png/list-unset-after.png`: the list of infill settings that can be overridden. The solid infill angle that is not set reads "Fill angle".
- `png/list-unset-before.png`: the same list with the previous build of this branch, before `ConfigItemUtils::config_item_to_string` handled optional integers: the value was blank. The review of the GUI found this, and the GUI unit test covers it.

Both texts go through translation, and their source files are listed in `resources/localization/list.txt`.

## Project files
A project stores a solid infill angle that is not set as JSON `null` in the 3.0 project file; it is never written as an empty string. An object override that is explicitly unset (to follow the fill angle when the print sets a solid infill angle) was dropped on load before this change. It is now loaded as an unset override. The 3MF round-trip test covers a set value and an unset one.

Print test: not needed. With the setting unset, nothing changes, and a set angle is the same kind of rotation as the fill angle.
