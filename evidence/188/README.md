# #188: Organic support standing on the object gets no bottom interface layers

Model `roof_on_block.obj` (self-made): a 30 x 30 x 3 mm block, a 40 x 30 mm plate 12 mm above the bed, held by a
post at its edge. The organic support of the plate stands on the block.

Root cause, `OrganicSupport.cpp` `organic_draw_branches`:
- A branch standing on the object starts inside the object's collision area, so its lowest slices are empty. The
  first non-empty slice rests on the object, but only branches that end "gracefully" on the model got a bottom
  contact, so no bottom interface was printed on the block.
- `TreeSupportCommon.cpp` took `support_material_bottom_interface_layers` as is, so -1 ("same as top interface
  layers") turned the organic bottom contacts off completely. Grid support and `SupportParameters` already handle -1.

Fix (`df83e8111e` on master `f064a3dab8`):
- The first non-empty slice of such a branch becomes its bottom contact, clipped to the placeable areas (the tops of
  the object), as the graceful case does. The bottom interface layers above it are added by the common support
  layer generator, as for grid support.
- -1 now means the number of top interface layers.

2.9.7 behaves like master (`cli.txt`), so this is a fix beyond parity.

## CLI (`cli.txt`, `e188.sh`, `blocktop.py`)
- Master and 2.9.7: organic support has no interface on the block top for -1, 0 or 2.
- Fix: organic support prints two interface layers on the block top (Z 3.4 and 3.6) for -1 and 2, and none for 0.
- Grid output is unchanged; it prints two interface layers for -1 and 2.

## Test
"SupportMaterial: Organic support standing on the object has bottom interface layers": the same model, with the
support threshold, `dont_support_bridges` and `thick_bridges` of the printer profiles. It measures support
interface over the block for bottom interface layers 2, -1 and 0. Master fails on 2 and on -1
(`test-master.txt`). The fix passes, and so does `[SupportMaterial]` (`test-fix.txt`). ctest 22/22 passes on the
fix. The "Impossible distance" error lines appear on master as well.

## Output changes (`corpus-hashes.txt`, `corpus188.sh`, `runhash.py`, `roletot.py`)
The outputs use arc fitting (G2/G3). `blocktop.py` and `roletot.py` include arcs through `gmoves.py`; `runhash.py` hashes every G-code line.
- Setup: master and fix, two runs each. The issue projects as they are (all with bottom interface layers 0), plus
  the standard models with organic support at bottom interface layers 0, -1 and 2, and grid support at 2.
- Result: 54 outputs; 41 identical and 7 shared between master and fix (run-to-run variation, #713).
- Changed:
  - `roof_on_block` and `A_upsidedown`, organic, -1 and 2: the intended change. On master, -1, 0 and 2 give the
    same output. The fix adds two bottom interface layers where the support stands on the model, with the same
    totals in both runs: support interface 4281 to 4801 mm and 875 to 1039 mm; the base shrinks by 353 and 132 mm.
    The two fix runs of `A_upsidedown` differ in order or placement only (#713).
  - `i234` (grid support; the change touches organic support only): six more runs of the fix build give both the
    master hash and the fix hash.
  - `i189` (organic, bottom interface layers 0, where the changed code is gated off): every run differs, on
    master as well. Five more fix runs give five more hashes.
- `i233` fails to load on master and on the fix (#233). `i231` and `i231nm` are written as binary G-code; they are
  hashed after conversion to text.

Print test: not done (label `needs-print-test`). The bottom interface now lies on the model, as with grid support.
