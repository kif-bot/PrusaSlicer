# #191 (part a): Organic support avoids other objects nearby

Branch `epic/20-support-avoid-objects` on master `701b134337`. Tree and organic supports used only the slices of
their own object. Now other objects, and other instances, whose XY bounding box lies within 10 mm of the object are
obstacles like the object itself. Part (b), the conflict warning on the command line, is in `evidence/191`.

All slicing here uses the `Prusa MK4 0.4` printer, `0.20mm SPEED @MK4 0.4` print and `Prusament PLA @MK4 0.4`
material profiles with `--support-material everywhere --support-material-style organic`. The exception is
`i191.3mf`, which is sliced with its own settings. "master" is a build of the same tree with the six changed library
files taken from master (`scripts/run-grid.sh`, `base191-launcher`). "change" is this branch.

## Support inside other objects (`inside.txt`)

| Model | master | change |
|---|---|---|
| `i191.3mf`, the project of #191 (two objects) | 192.1 mm of support of lid_art.stl inside Case.stl | 0.0 mm |
| `models/g5c.3mf`: 25 tables, each with a block under one side of its plate | 89093 mm inside the blocks on 39 layers | 0.0 mm |

`i191.3mf` is measured with `scripts/crossobj.py` (support of one object inside the outer perimeters of another).
`g5c.3mf` has no object labels in the G-code, so `scripts/inbox.py` measures the support inside the known block
rectangles (shrunk by 0.5 mm) below their top. Both read G2/G3 arcs as chords.

## Slicing time and memory, 5 x 5 grid (`gate.md`)

Three runs each, the master and change builds alternating, on 16 reserved cores. Wall time and peak RSS of the
command line slicer (`scripts/tm.py`). The tables (`scripts/mkgrid.py`) are a 30 x 30 x 2 mm plate on a
4 x 4 x 12 mm post.

| Grid | master time (s) | change time (s) | time | master peak RSS (MB) | change peak RSS (MB) |
|---|---|---|---|---|---|
| `g5o.3mf` 25 tables, 3 mm apart (25 objects) | 7.71, 7.29, 7.76 (mean 7.59) | 7.46, 7.68, 7.51 (mean 7.55) | -0.5 % | 2039 | 2015 |
| `g5i.3mf` 25 tables, 3 mm apart (1 object, 25 instances) | 2.87, 2.79, 2.99 (mean 2.88) | 2.79, 2.80, 2.82 (mean 2.80) | -2.8 % | 1904 | 1892 |
| `g4s.3mf` 16 tables, 15 mm apart (16 objects) | 5.07, 5.53, 5.20 (mean 5.27) | 5.06, 5.11, 5.08 (mean 5.08) | -3.5 % | 1812 | 1811 |
| `g5c.3mf` 25 tables, each with a block under its plate, 3 mm apart (50 objects) | 8.75, 8.89, 8.98 (mean 8.87) | 8.87, 9.14, 9.16 (mean 9.06) | +2.1 % | 2119 | 2032 |

The difference is within the spread of the runs. In `g5o` and `g5i` the neighbours are obstacles, but the
support does not reach them, so the output is unchanged (`grid-hashes.txt`). `g5c` is the case where the support
avoids the blocks.

## Unchanged output

- `g4s.3mf`, the tables 15 mm apart (beyond the margin): the unordered hash is the same in all 3 master and all 3
  change runs (`grid-hashes.txt`). The full file hash differs between runs of the same build, master included,
  most likely because of #778 (object label ids follow the memory order of the objects, part of #713), so the
  comparison uses the hash of the extrusions regardless of their order (`scripts/runhash.py`).
- Corpus (`scripts/corpus.sh`: the E25 issue projects and standard models with snug, grid and organic support,
  single objects), 2 runs per build: 53 of 53 files have the unordered hash of a master run (`corpus-hashes.txt`).
- The test "Organic support ignores an object farther away" checks that the support polylines of a table with a
  block 20 mm away are equal to those of the table alone.

## Tests

- `test-master.txt`: the new tests built with the master library files. The block test finds support inside the
  block on every layer from 0.2 to 7.8 mm. Moving a block next to the table does not invalidate the support of the
  table. The test of sequential printing calls the new function and is left out.
- `test-fix.txt`: with this change, the 4 new tests, `[SupportMaterial]` and `[PrintApply]` pass; on the commit
  `cfec49116b` also the full ctest (22/22).

## Limits

- The obstacles are found by the XY bounding boxes with a 10 mm margin. A branch that would move farther than 10 mm
  out of the bounding box of its object does not see objects beyond it.
- One support is generated per object and printed under all its instances, so it avoids the neighbours of all its
  instances together.
- With a raft, the raft layers and their first-layer expansion do not take the other objects into account (not
  measured here): #804.
- Moving an object regenerates the supports of the tree-supported objects near its old and new place.
