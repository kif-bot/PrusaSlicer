# #276 review round 2 (PR #985)

Answers to review r1 of PR #985. Three commits on top of `c9a91be297`, on master `40fb171eca`:

- `0f1c04310e` Tests: The walls of a virtual extruder area with other painting and over sparse infill (F2, F3)
- `2432ac4183` PrintApply: Keep the mark of the area of a virtual extruder on its fuzzy skin part (F1, with its test)
- `3dae1907c9` PrintObjectSlice: Keep the area of a virtual extruder in the parent region without a marked region (F5)

Job 1 (`results/job1`, `scripts/job.sh`) built `b87878638a`: the same three commits with a first version of the
tests, the slicer code identical to the head. One of its tests failed in its own reference (below), so job 2
(`results/job2`, `scripts/jobb.sh`) built `d41378b468`, which has the tree of the head (`3dae1907c9` only rewords the
message of the tests commit). The corpus, the fuzzy skin cases and the region growth come from job 1: the slicer is
the same.

## Tests: which test fails without which commit (job 2)

Each `[VirtualExtruder]` test case on its own (`results/job2/summary.txt`, `results/job2/test-*.log`):

| test | head | without the fuzzy skin fix | without commit 3 (`PrintObject.cpp`) | master + the tests |
|---|---|---|---|---|
| The area painted with a virtual extruder is a region with walls on every layer | pass | pass | pass | **fail** |
| The modifier of a virtual extruder is a region with walls on every layer | pass | pass | pass | **fail** |
| Physical and virtual painting of three extruders keeps every area a region of its own (F3 a) | pass | pass | pass | **fail** |
| The area of a virtual extruder of the extruder of the box is a region with walls on every layer (F3 c) | pass | pass | pass | **fail** |
| Areas of two virtual extruders and of a physical extruder next to each other keep their walls (F3 b, e) | pass | pass | pass | **fail** |
| Walls of a part of a virtual extruder starting inside the box get a bridge and a solid layer under them (F2) | pass | pass | **fail** | **fail** (1) |
| Fuzzy skin painted over the area of a virtual extruder shares the walls of the area (F1) | pass | **fail** | pass | **fail** |

(1) On master the test stops where it looks for the part in the regions marked with the virtual extruder (master has
none). The case for commit 3 is the column before: no solid layer and no bridge under the walls of the part starting
on a layer of extruder 1 (`covered_area` 0 against 0.9 and 0.75 of the area under the walls).

On the head: `[VirtualExtruder]` 784 assertions in 7 test cases, `[Multi]` 4328 assertions in 37 test cases, full
ctest (Xvfb, software GL) 22/22.

The first commit of the branch (the two tests of `cb585cb0bf`) fails on its own tree: the tests come before the fix,
on purpose. The commits of this round carry their tests with the fix.

Job 1, test "Areas of two virtual extruders...": its reference painted three sides next to each other with extruder
2, and the segmentation then paints the middle of the box with extruder 2 as well (`results/diag.txt`, a temporary
test `scripts/diag.cpp`, not committed: layers 3-15 of "R2 F2 B2" have the middle in region 1). That is the
segmentation of physical paint, same on master. The head was right in the same run ("R3 F4 B2": the right side
alternates between the regions of extruder 1 and 2 of the virtual extruder 3, the front is the region of extruder 1 of
the virtual extruder 4, the back the region of extruder 2, all different, all with walls). The reference of the test
is now two boxes, each with at most two sides of one extruder next to each other.

## F1: fuzzy skin over the area of a virtual extruder

The fuzzy skin region of a painted region or a volume region gets the mark of its parent (without a virtual extruder
the mark is empty, as before). Corpus cases (`scripts/mkcases.py`, `models/*-fz.3mf`): the side of the box painted
with the virtual extruder (or with tool 2) and with fuzzy skin. Over the whole print (`results/fuzzy/virtual-fuzzy-walls.md`,
`scripts/wallsum.py`):

| XL | wall paths | walls | solid infill |
|---|---|---|---|
| master | 296 | 41.5 m | 42.0 m |
| previous head `c9a91be297` | 486 | 54.7 m | 21.7 m |
| head | 392 | 51.5 m | 21.6 m |
| physical paint of tool 2, head | 392 | 51.5 m | 21.6 m |

INDX the same (298 / 488 / 394 / 394 paths). The previous head had the extra wall loop inside the area (94 paths, 3.2
m of walls more than physical paint); the head has those of physical paint.

Fuzzy skin is random in every run (`std::random_device` in `FuzzySkin.cpp`), so its G-code is not byte-comparable,
not even between two runs of one binary. Physical paint with fuzzy skin (`*-side-2-fz`) is compared by structure
instead (`scripts/cmp_fuzzy.py`, `results/fuzzy/physical-fuzzy-structure.md`): per layer and tool, every extrusion
that is not a wall has the same segments, and the walls the same number of paths, on master, the previous head and
the head; the wall lengths differ by the random fuzzy points only (up to 2.3 % per layer on the XL, 11.9 % on one
INDX layer, the same between master and the previous head as between master and the head).

## F9: corpus

- The 27 slices of job 6 again with the head (`results/corpus/runs-c-head.txt`): the 19 without a virtual extruder
  byte-identical to master `40fb171eca` (`cmp-c-master-head.md`), all 27 identical to the previous head
  (`cmp-c-prev-head.md`): F5 and the fuzzy fix change nothing there.
- New: virtual extruders defined in the printer but painting with physical tool 2 only (`*-side-2-vedef`, XL and
  INDX): byte-identical to master and to the previous head (`cmp-x-master-head.md`, `cmp-x-prev-head.md`).
- New: the fuzzy skin cases above.

## F4: region growth (`results/growth`, `scripts/mkgrowth.py`, `models/growth.3mf`)

The INDX box painted on its four sides: virtual extruder 9 (tools 1, 2), 10 (tools 3, 4), 11 (tools 1, 2, 3) and
physical tool 4. Three runs each, under a resident set limit of 8 GB (`memrun.py --kill-above`):

| | regions (G-code header) | wall s | peak resident set |
|---|---|---|---|
| master `40fb171eca` | 5 | 2.8 / 3.6 / 4.4 | 1031-1043 MB |
| head | 12 | 2.8 / 2.8 / 7.2 | 1045-1048 MB |

The 7 extra regions are the marked regions of the three virtual extruders (2 + 2 + 3 tools). Time and memory stay
within the noise of the build host (7.2 s is one run of three; the start of the application is about 1 GB and most of
the time). The earlier perf numbers (`../results/perf`) were measured on commit 2 (`4022a20ab6`) against master
`3eb457e631`.

## F5: an area without a marked region

`apply_mm_segmentation()` now trims the parent region only by the areas that went into a marked region; an area
without one stays in the parent region, as on a layer where the virtual extruder does not resolve. Chosen over a hard
failure: it should not happen (`generate_print_object_regions()` makes a marked region for every extruder the virtual
extruder can resolve to) and a print with the area in the parent region is what the slicer does on unresolved layers
already; a failure would stop the slice of the user for a case nobody can fix in the project. The assert stays for
debug builds. No case reaches it; the corpus does not change.

## Not covered

- Gradient virtual extruders (auto and explicit range, with layers that stay unresolved): not in the tests nor the
  corpus.
- The fuzzy skin region of a volume of a virtual extruder (a modifier of the virtual extruder with fuzzy skin painted
  on it) prints with the first component of the virtual extruder on every layer, as on master (review F10): not
  changed here.
- A print test.

## Build tree

After job 2 the build tree "build" is at master `40fb171eca` with the tests of the head (stage 4 of `jobb.sh`).
