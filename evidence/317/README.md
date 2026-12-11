# #317: the seam of an inner loop lands in the middle of a far wall

Branch `epic/317-inner-loop-seam-projection`:
- a0d4582782: the fix (`SeamPlacer.cpp`) and the test of the far path;
- 755dfbb329 (review round 1): a test of the near path, both tests with the Arachne and the Classic
  perimeter generator, and a clearer comment. It changes no code, only a comment and tests.

Base: master 6aa39e47ff (with #867 and #864). Head: the same master plus the branch.
All models are generated: the U-rails by `../39/scripts/gen_urail.py`, the other E39 models by the
`../39/scripts/gen_*.py` scripts. The E18 corpus projects come from the public upstream reports and are
not included here. The #317 reporter's project was not used for this evidence.

## Root cause
Seams are chosen only on the outer outlines of a layer. Each extrusion loop takes the seam of the
outline whose bounding box is closest (`choose_closest_seam`). `project_to_extrusion_loop` then moves
that seam along the corner normal by the whole distance to the loop. That works for an inner loop of
the same wall, about one line width away. A U-shaped layer has one external loop around the whole U,
but a separate inner loop in each rail. The inner loop of the far rail takes the outer seam, about
76 mm away. Moving the seam 76 mm along the diagonal corner normal lands in the middle of that rail.

## Fix
When the loop is more than `max_depth` = 2 * (perimeters + 1) * (width of the widest path of the loop)
away from the seam, the seam goes to the loop point nearest to it. With 2 perimeters of 0.45 mm that is
2.7 mm. Closer loops are projected along the normal as before. Staggered inner seams are skipped for a
far loop, because staggering by the distance to the loop would move the seam just as far along the wall.

## Unit tests (fail on base, pass on head)
`tests/fff_print/test_seam_aligned.cpp`:
- "Seam of an inner loop far from the outer seam": a U of two 100 x 2.5 mm rails with r 3 mm inner
  fillets, 10 mm high. On every layer with a single outer loop, the seam of each inner loop must lie
  within 3 mm of the loop point nearest the outer seam. It runs with and without staggered inner seams,
  and with the Arachne and the Classic perimeter generator.
- "Seam of an inner loop of the same wall" (review round 1), the guard for the near path: a cylinder
  (r 10 mm, 3 perimeters). Without staggering every inner seam must be within 0.2 mm of the loop point
  nearest the outer seam; with staggering, 0.2 to 3 mm away. Same generators.

To show that the guard catches a threshold that is too small, both tests also ran on a mutant whose
`max_depth` is 0 (`scripts/build2.sh`, tag `mut`). Outputs: `tests/r2/` (for a0d4582782 alone, with
Arachne only: `tests/test-{base,head}.txt`).

| Build | far U test | same-wall test | `[Seams]` test cases |
|---|---|---|---|
| base (master 6aa39e47ff) | **FAILS**: Arachne 34 of 68 more than 3 mm off, worst 53.43 mm; Classic 34 of 68, worst 53.43 mm; with and without staggering | passes (208 assertions) | 44 of 45 |
| mutant, `max_depth` = 0 | passes | **FAILS**: 68 of 208 assertions, the staggered inner seams at 0 mm | 44 of 45 |
| head 755dfbb329 | passes | passes | 45 of 45 |

Full ctest on 755dfbb329: 22 of 22 suites pass (`tests/r2/ctest-head.txt`; on a0d4582782 also 22 of 22,
`tests/ctest-head.txt`).

## CLI slices of the U-rails (Core One HF 0.4, 0.20mm SPEED, Prusament PLA, Arachne)
`scripts/an317seam.py` measures, on every layer with one external loop, the distance from each closed
inner loop's start to the loop point nearest the external seam (`corpus/inner-seams.txt`).

| Model / setting | inner loops | base: more than 3 mm off | head: more than 3 mm off |
|---|---|---|---|
| U-rail, r3 fillets (aligned) | 100 | 50 (53.05-53.47 mm) | 0 |
| same, staggered inner seams | 100 | 50 | 0 |
| same, scarf seam everywhere | 100 | 50 | 0 |
| same, 3 perimeters | 200 | 99 | 0 |
| same, 4 perimeters | 298 | 99 | 0 |
| same, random seam | 100 | 11 | 0 |
| same, rear seam | 100 | 0 | 0 |
| U-rail, r1 fillets | 100 | 0 | 0 |
| U-rail, sharp corners (3 variants) | 100 each | 0 | 0 |
| lid box h30 / with 5 perimeters | 24 / 82 | 0 / 0 | 0 / 0 |

With r1 fillets or sharp corners the outer seam sits on the end wall, next to both rails, so nothing
reproduces there. On base, the 5-perimeter lid box has inner loops in its top U that are 78 mm from the
outer seam. Their projection lands only 1.13 mm from the nearest point, which is below the 3 mm limit.

## Corpus: base against head (Arachne)
`scripts/slice.sh` slices every line of `scripts/list.txt`, at most 4 at a time; `scripts/cmp317.py`
compares the files (`corpus/compare.txt`). The generator time stamp is ignored and the random metadata
UUIDs are masked. 87 G-code files (the i173 project gives two beds per slice).

For each moved loop, `compare.txt` gives its distance from the nearest start of another external loop
on the layer. That approximates the depth projected over (for i168 and i169: 17.55 and 53.34 mm, the
contour seam the hole took).

**71 identical**: all E39 boxes, rounded boxes, lid boxes, cups, bridge, scarf and painted models,
also with XY size compensation; the U-rails with r1 fillets and sharp corners; the U-rail with rear
seam; i166 (also staggered), i167 (also scarf, staggered, XY compensation), i171, i172; every
`--staggered-inner-seams` variant of the boxes, cups and projects.

**16 differ**, each explained:

| File | What moved | Why |
|---|---|---|
| urail_fillet3, _stag, _scarf | 50 inner loops, 53.05-53.47 mm | far rail loop, 75.6-76.4 mm from the outer seam: the fix |
| urail_fillet3_p3, _p4 | 100 / 149 inner loops, 1.0-53.6 mm | the same, for each inner loop of the far rail |
| urail_fillet3_random | 12 inner loops | far loops, 8.8-78 mm from the random outer seam |
| urail_fillet3_nearest | 106 loop starts, including external | nearest mode picks each seam near the previous position: one moved inner seam changes the travel and so the following seams |
| lidbox_h30_p5 | 15 inner loops on z 27.2-30.0, 1.13 mm each | inner loops of the top U, 78 mm from the outer seam: now the nearest point |
| i168 | 2 external hole loops on z 15.50 (one per object), 1.69 mm | a 4 mm hole had no seam outline of its own on that layer and took the contour's rear seam, 17.5 mm away. Base projected it along the contour's normal (start x = contour seam x); head takes the hole point nearest that seam. Both are at the rear of the hole |
| i169 | 1 external hole loop on z 0.2, 0.25 mm | the same, a 5.6 mm hole on the first layer, contour seam 53 mm away |
| i173 (6 files: plain, XY -0.1, rear; 2 beds each) | many | painted fuzzy skin, random by design: see below |

Every change is by construction in a loop that is more than `max_depth` from its seam, because closer
loops take the unchanged code path and staggering is skipped only for far loops.

### i173 (painted fuzzy skin)
`scripts/fuzz317.py` compares three base runs and two head runs (`corpus/fuzzy-i173.txt`). A loop start
counts as changed by the fix only when the three base runs agree, the two head runs agree, and base and
head differ. All moved loop starts on bed 1, and on every rear-seam slice, also vary between runs of a
single binary. On bed 2 (plain and XY -0.1), 2 small inner loops (1.07 and 1.45 mm across) change on
each of the layers z 6.2-7.0, moving 0.51 and 0.87 mm. Each is a small separate inner loop in a thin part
of the island. Its seam outline is beyond `max_depth`, so it now starts at its point nearest that seam.

### Classic perimeter generator (review round 1)
`scripts/classic.txt`, base master 6aa39e47ff against head 755dfbb329 (`corpus/compare-classic.txt`).
16 slices, **12 identical**: box h30, rounded box r6 h30 and cup h30 (each also with staggered inner
seams), lid box h30 and with 5 perimeters, the r1 U-rail, i166, and i167 (also staggered). 4 differ:
- urail_fillet3 and its staggered variant: 50 inner loops of the far rail, 75.6-76.4 mm from the outer
  seam, move 53.06-53.46 mm to the point nearest the seam (the fix);
- urail_sharp: with Classic the far rail also gets the outer seam (75.8 mm away). Its normal projection
  landed 0.37 mm from the nearest point, below the 3 mm limit; now it starts at that point (49 loops);
- i169: the same first-layer hole as with Arachne, 0.28 mm.

### Multi-region layers (review round 1)
i166 (speed-only modifier) and i167 (modifier with 3 perimeters instead of 2) are modifier volumes that
split the wall: each region gets its own closed external and inner loops along the internal region
boundary (see `evidence/18`). Both are byte-identical on base and head: with Arachne (i166 also
staggered; i167 also staggered, scarf and XY compensation) and with Classic (i167 also staggered).
A painted multi-material layer was not sliced: no such model is in the corpus.

### Head re-slice
The whole list was sliced again on 755dfbb329 (`corpus/head-rerun.txt`). It is identical to the
a0d4582782 slices except i173, whose painted fuzzy skin differs between any two runs.

## Files
- `scripts/build.sh`, `build2.sh`, `ctest.sh`, `slice.sh`, `list.txt`, `classic.txt`: build, tests and
  slices (`<deps prefix>` is the dependency bundle).
- `scripts/an317seam.py`, `cmp317.py`, `fuzz317.py`, `gcode.py`: analysis (`python3 -B`; G2/G3 arcs are
  parsed by `gcode.py`. Seam starts are endpoints, so measuring loops as chords does not change the numbers).
- `tests/`: unit test, `[Seams]` and ctest outputs; `tests/r2/` for review round 1. `corpus/`: comparison
  outputs.
