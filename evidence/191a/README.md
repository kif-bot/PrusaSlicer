# #191 (part a): Organic support avoids other objects nearby

Branch `epic/20-support-avoid-objects` (PR #803). Library code: r2 (`4878b759d8`, on master `701b134337`); tests extended after the r2 and r3 reviews (head `a299d0490a`); merge result on master `ebdad07e7b`. Tree and organic supports used only the
slices of their own object. Now the instances of other objects whose XY bounding box lies within 10 mm of the
object are obstacles like the object itself. For an object with several instances, an obstacle counts only if it is
next to every instance at the same offset (see Limits); the instances of one object are never obstacles to each other. Part (b), the conflict warning on the command line, is in
`evidence/191`.

All slicing here uses the `Prusa MK4 0.4` printer, `0.20mm SPEED @MK4 0.4` print and `Prusament PLA @MK4 0.4`
material profiles with `--support-material everywhere` and organic support unless stated otherwise. The exception is
`i191.3mf`, which is sliced with its own settings. "master" is a build of the same tree with the changed library files
taken from master (`base191-launcher`). "change" is this branch (`pr2-launcher`). Scripts: `scripts/run-r2.sh` (r2),
`scripts/run-grid.sh` (r1).

## Support inside other objects (`inside.txt`, r1; r2 gives the same G-code for both models, `grid-hashes.txt`)

| Model | master | change |
|---|---|---|
| `i191.3mf`, the project of #191 (two objects) | 192.1 mm of support of lid_art.stl inside Case.stl | 0.0 mm |
| `models/g5c.3mf`: 25 tables, each with a block under one side of its plate | 89093 mm inside the blocks on 39 layers | 0.0 mm |

`i191.3mf` is measured with `scripts/crossobj.py` (support of one object inside the outer perimeters of another).
`g5c.3mf` has no object labels in the G-code, so `scripts/inbox.py` measures the support inside the known block
rectangles (shrunk by 0.5 mm) below their top. Both read G2/G3 arcs as chords.

## Slicing time and memory (`gate.md`, r2)

Five runs per grid and build on 16 reserved cores, the order of master and change alternating between runs. Wall time
and peak RSS of the command line slicer (`scripts/tm.py`). The tables (`scripts/mkgrid.py`) are a 30 x 30 x 2 mm
plate on a 4 x 4 x 12 mm post; the 100-table grids use half-size tables with a random offset of up to 1 mm, so that the
offsets between neighbours all differ.

| Grid | master median (s) | change median (s) | time | fastest master / change (s) | master runs | change runs | peak RSS master / change (MB) |
|---|---|---|---|---|---|---|---|
| `g5o.3mf` 25 tables 3 mm apart, 25 objects | 7.27 | 7.39 | +1.7 % | 7.08 / 7.02 (-0.8 %) | 12.90, 7.24, 11.45, 7.27, 7.08 | 7.02, 7.77, 7.39, 7.09, 7.54 | 2012 / 2015 |
| `g5i.3mf` 25 tables 3 mm apart, 1 object x 25 instances | 2.65 | 2.79 | +5.3 % | 2.61 / 2.56 (-1.9 %) | 2.65, 2.65, 2.66, 2.61, 7.23 | 3.10, 2.79, 2.56, 2.69, 12.02 | 1862 / 1848 |
| `g5c.3mf` 25 tables each with a block under the plate, 50 objects | 9.16 | 9.20 | +0.4 % | 8.60 / 8.66 (+0.7 %) | 9.16, 8.60, 18.64, 9.21, 9.13 | 19.63, 8.66, 15.06, 9.20, 8.91 | 2085 / 2030 |
| `g10o.3mf` 100 half-size tables 3 mm apart (+-1 mm jitter), 100 objects | 16.65 | 14.86 | -10.8 % | 14.75 / 14.50 (-1.7 %) | 14.75, 16.65, 16.02, 17.24, 16.82 | 14.55, 21.41, 15.46, 14.86, 14.50 | 2309 / 2303 |
| `g10i.3mf` 100 half-size tables 3 mm apart (+-1 mm jitter), 1 object x 100 instances | 2.73 | 3.01 | +10.3 % | 2.65 / 2.75 (+3.8 %) | 2.81, 2.73, 2.65, 2.70, 12.20 | 3.01, 2.75, 3.42, 2.77, 6.61 | 2075 / 2073 |
| `g4s.3mf` 16 tables 15 mm apart, 16 objects | 4.99 | 5.27 | +5.6 % | 4.92 / 5.03 (+2.2 %) | 4.99, 8.54, 4.95, 5.64, 4.92 | 5.27, 5.33, 5.03, 11.22, 5.06 | 1781 / 1775 |

Single runs of both builds took up to 2x longer (other work on the machine), so the table gives the median and the
fastest run. `g4s` has no obstacles at all, and neither have `g5i` and `g10i` (instances of one object), so their differences show the
spread of the measurement. The change is within
that spread for all grids. In all grids except `g5c` the supports do not reach the neighbours, so the output is the same
as on master and the time shows the cost of finding the obstacles.

## Unchanged output (`grid-hashes.txt`, `corpus-hashes.txt`)

The full file hash differs between runs of the same build, master included, most likely because of #778 (object label
ids follow the memory order of the objects, part of #713). So the comparison uses the hash of the extrusions regardless
of their order (`scripts/runhash.py`).

- Organic support, r2, 5 runs each: `g4s` (15 mm apart, beyond the margin), `g5o`, `g5i`, `g10o`, `g10i` have the
  master hash in all runs. `g5c` has one hash on master and one with the change, in all runs.
- Grid and snug support on `g5c` and `g10o` (r2): the same as master.
- `t2b.3mf`, a table with two instances and a block next to the first only (r2): the same as master, and both builds
  print the G-code conflict warning (#760).
- Corpus (r1, `scripts/corpus.sh`: the E25 issue projects and standard models with snug, grid and organic support;
  single objects), 2 runs per build: 53 of 53 files have the unordered hash of a master run.

## Tests

- `test-master.txt`: the r2 version of the new tests built with the master library files (not rerun for the later test
  additions; the instances test uses a function that master does not have). Failing on master:
  - the block test, single instance and two instances with the block next to both: support inside the block on every
    layer from 0.2 to 7.8 mm;
  - invalidation: the block moving next to the table and away again, the table moving over the block, the block
    deleted, switching sequential printing: the support of the table stays valid.
- `test-fix.txt`: with this change, the new tests (7 since r3), `[SupportMaterial]` and `[PrintApply]` pass; the full build and
  ctest of the commit at the end.

## Limits

- The obstacles are found by the XY bounding boxes with a 10 mm margin. A branch that would move farther than 10 mm
  out of the bounding box of its object does not see objects beyond it.
- One support is generated per object and printed under all its instances. A neighbour next to only some instances of
  an object is ignored, as on master: the support may reach into it, and the G-code conflict check warns (#760). This
  includes the other instances of the same object.
  Follow-up: #811.
- With a raft, the raft layers and their first-layer expansion do not take the other objects into account (not
  measured here): #804. The raft of an obstacle is not an obstacle either.
- An obstacle is one object at one offset. Separate objects with the same shape, each next to a different instance,
  are not one common obstacle and are ignored.
- Where the support rests on a neighbour, the tests check only that support is there, not the bottom contact or the
  bottom interface layers (#750).
- The tests and the evidence use organic support. Tree support shares the code but was not run separately.
