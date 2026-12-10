# #188: Organic support standing on the object gets no bottom interface layers

Model `roof_on_block.obj` (self-made): a 30 x 30 x 3 mm block, a 40 x 30 mm plate 12 mm above the bed, held by a
post at its edge. The organic support of the plate stands on the block.

Root cause, `OrganicSupport.cpp` `organic_draw_branches`. Only branches that end "gracefully" on the model got a
bottom contact. Branches that reach the object otherwise got none:
- With a bottom contact distance, such a branch starts inside the object's collision area, so its lowest slices are
  empty. The first non-empty slice rests on the object.
- Without one (zero contact distance, as in the soluble and breakaway print modes), its first slice is not empty, and
  the "drop down" path has nothing to drop. The first slice rests on the object right below it.

`TreeSupportCommon.cpp` also took `support_material_bottom_interface_layers` as is, so -1 ("same as top interface
layers") turned the organic bottom contacts off completely. Grid support and `SupportParameters` already handle -1.

Fix:
- `df83e8111e`, on master `f064a3dab8`: the first non-empty slice becomes the bottom contact, and -1 means the number
  of top interface layers.
- `6eb3afc1a0`, after review r1:
  - with nothing to drop down, the first slice becomes the bottom contact;
  - a branch ending gracefully on the bed no longer asks for placeable areas (there are none on the bed; this only
    removes error log lines).

The contacts are clipped to the placeable areas (the tops of the object), as in the graceful case. The bottom
interface layers above a contact are added by the common support layer generator, as for grid support.

2.9.7 behaves like master (`cli.txt`), so this is a fix beyond parity.

## CLI (`cli.txt`, `cli-zero-gap.txt`, `e188.sh`, `e188z.sh`, `blocktop.py`)
- 0.2 mm contact distance:
  - Master and 2.9.7: organic support has no interface on the block top for -1, 0 or 2.
  - Fix: two interface layers on the block top (Z 3.4 and 3.6) for -1 and 2, and none for 0.
  - Grid: unchanged, two layers for -1 and 2.
- Zero contact distance:
  - Master: no organic interface on the block.
  - Fix: Z 3.2 and 3.4 for -1 and 2, and none for 0.
  - Grid: two layers for -1 and 2.

## Test
"SupportMaterial: Organic support standing on the object has bottom interface layers" uses the same model with 3 top
interface layers. It counts the layers with support interface over the block:
- 2 layers for bottom interface layers 2;
- 3 for -1;
- 0 for 0;
- 3 for -1 with zero contact distances.

`dont_support_bridges` is off (the plate is otherwise left unsupported over the block). The threshold and
`thick_bridges` are those of the printer profiles.

Results:
- Master fails the checks for 2, for -1 and for -1 without a gap (`test-master.txt`).
- The fix passes, and so does `[SupportMaterial]` (`test-fix.txt`).
- ctest 22/22 passes on the fix.
- The "Impossible distance" error lines appear on master as well.

## Output changes (`corpus-hashes.txt`, `corpus188.sh`, `runhash.py`, `roletot.py`)
The outputs use arc fitting (G2/G3). `blocktop.py` and `roletot.py` include arcs through `gmoves.py`; `runhash.py`
hashes every G-code line.

Setup: master and fix `6eb3afc1a0`, two runs each. The issue projects as they are (all with the Prusa profile value
of 0 bottom interface layers), plus the standard models with organic support at bottom interface layers 0, -1 and 2,
and grid support at 2.

Result: 54 outputs. 40 are identical, 7 have hashes shared between master and the fix (run-to-run variation, #713),
and 7 changed:
- `roof_on_block`, `A_upsidedown` and `extruder_idler`, organic, -1 and 2: the intended change. On master, -1, 0 and
  2 give the same output. The fix adds bottom interface layers where the support stands on the model, and the
  totals are the same in both runs:
  - `roof_on_block`: support interface 4281 to 4801 mm (2 to 4 layers).
  - `A_upsidedown`: 875 to 1039 mm (4 to 6 layers).
  - `extruder_idler`: 513 to 577 mm (29 to 40 layers). The 11 new layers are on the model: five pairs (contact and
    one interface layer, at Z 6.6/6.8, 7.2/7.4, 20.4/20.6, 23.8/24.0 and 28.8/29.0) and one layer at Z 4.6, next to an
    existing interface layer at 4.4, and floating support (`floating2.py`) stays at 8.1 mm.
- `i189` (organic, bottom interface layers 0, where the changed code is gated off): every run differs, on master as
  well. Five more runs of the first fix build give five more hashes.

`i234` (grid) has hashes shared with master in this run, and its repeated runs give both hashes. `i233` fails to load
on master and on the fix (#233). `i231` and `i231nm` are written as binary G-code; they are hashed after conversion
to text.

Follow-up: #753 (the bottom contacts of dropped-down branches are one layer off; older, also in 2.9.7).

Print test: not done (label `needs-print-test`). The bottom interface now lies on the model, as with grid support.

## Limits

Branches dropped down onto sloped or curved surfaces of the object can still get partial or no bottom interface. This
is older behaviour (master also prints some interface under them), tracked in #753. Measured in review r2 with a 0.2 mm
gap and 2 bottom interface layers (interface / support resting on the model, mm): flat tops and 45 and 60 degree ramps
all interface; 30 degree ramp 196 / 225; 15 degree ramp 131 / 274 (master 110 / 276); dome 26 / 33; cone 5 / 30.
