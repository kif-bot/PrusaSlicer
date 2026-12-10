# V3: sequential printing, 3.0 compared with 2.9.7 (epic #7)

Validation V3 of epic #7 (`E07-sequential`, section 5 of the spec): the same corpus of layouts goes through PrusaSlicer 2.9.7 and 3.0. Per layout the comparison covers:
- the sequential collision verdict;
- after the sequential arrange (run twice on each side): the bed count, positions and print order;
- the G-code object order.

**Result:** the verdicts agree on 29 of 30 layouts. All arranges are valid and stable on both sides. One 3.0 divergence was found and filed: #707. A 3.0 CLI crash found on the way was filed as #708.

## Versions and setup

| | 2.9.7 | 3.0 |
|---|---|---|
| Build | the released 2.9.7 (Flathub `com.prusa3d.PrusaSlicer` 2.9.7), headless CLI; a comparison driver built from the `version_2.9.7` sources | Release build of `origin/master` 69061cd24c, CLI |
| Collision verdict | 2.9.7's CLI never prints the verdict: `check_seq_conflict()` runs in `Print::process()`, but only the desktop app shows it. The driver (`tools/seqdriver297/`) loads the same config and 3MF and calls the same check per bed. | the CLI warning `Extruder will crash into A while printing B.`, and the exit code of `--fail-on-sequential-collision` (3 on a collision) |
| Sequential arrange | 2.9.7 has it only in the desktop app. The driver runs the same `SeqArrange` class (process, then apply) and writes one 3MF per bed. | the CLI arrange (default for STL input). `--merge` of the layout's STL files, plus `--duplicate N` for the instance layouts, exported with `--export-3mf` and sliced again. |
| G-code order | the released CLI, `--gcode-label-objects octoprint --no-binary-gcode` | `--gcode-label-objects octoprint` |

Notes on the driver build:
- The driver uses the 3.0 dependency bundle. The solver-relevant dependencies are identical to 2.9.7's pins: Z3 4.15.1, CGAL, Qhull and NLopt.
- Boost, TBB, Blosc, OpenEXR and OpenVDB were built from 2.9.7's own `deps/` (the bundle lacks Boost.Log and OpenVDB 8).
- See `tools/build297.sh`.

Profiles (`tools/profiles.sh`): the same printer on both sides, with the 0.20 mm SPEED (or NORMAL) print profile and Prusament PLA.

| Key | Printer |
|---|---|
| mk4s | MK4S HF0.4 |
| c1 | CORE One HF0.4 |
| c1l | CORE One L HF0.4 |
| xl | XL 0.4 |
| mini | MINI 0.4 |
| mk39 | MK3.9 0.4 |
| custom | MK2.5S 0.4 |

- 3.0 lists only the HF0.4 variant for MK4S and the CORE One printers, so 2.9.7 uses that variant as well.
- "custom" is the MK2.5S. Neither version has a gantry geometry for it, so both use the generic `extruder_clearance_radius`/`extruder_clearance_height` model.
- 3.0 has no `--printer-model` and refuses a 2.x INI of an unknown model, so a printer outside the vendor bundle could not be used.

The corpus has 30 layouts (`tools/gen_corpus.py` and `tools/add_issue96.py`, listed in `results/layouts.json`):
- 29 generated layouts on 7 printers: tall-first and short-first, two tall objects, colliding and non-colliding pairs, instances, objects of almost the bed size, a rotated object, and 6 to 10 mixed objects for arrange;
- the public #96 project (`small-tree-2.zip`, the attachment of upstream `prusa3d/PrusaSlicer#15101`). It is not committed here; `tools/add_issue96.py` takes the downloaded file.

## Results

"A / B" means "the extruder will crash into A while printing B".

- **Valid:** no collision on any bed after the arrange.
- **Stable:** runs 1 and 2 gave the same beds, order and positions.
- **Same positions:** the object outline centres in the G-code agree within 0.15 mm.

Full data: `results/summary.json`, `results/table.md`, the 2.9.7 driver output (`results/driver297-run*.jsonl.txt`), and the 3.0 log lines and exit codes (`results/cli30-log-summary.txt`, `results/cli297-exit-codes.txt`).

| Layout | Printer | 2.9.7 result | 3.0 result | Comparison | Verdict |
|---|---|---|---|---|---|
| `mk4s-short-far` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, same positions | match |
| `mk4s-short-close` | mk4s | A / B; arrange 1 bed, valid | A / B (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, same positions | match |
| `mk4s-short-medium` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, same positions | match |
| `mk4s-tall-first` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `mk4s-short-first` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `mk4s-two-tall` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `mk4s-instances-far` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same (names differ); arrange different solution | match (2.9.7 names a plain-3MF object with several build items after the file; cosmetic) |
| `mk4s-instances-close` | mk4s | mk4s-instances-close / mk4s-instances-close; arrange 1 bed, valid | part / part (strict exit 3); arrange 1 bed, valid | G-code order same (names differ); arrange different solution | match (same pair; naming as above) |
| `mk4s-near-bed` | mk4s | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same (names differ); arrange different solution | match (naming as above) |
| `mk4s-near-bed-plus` | mk4s | plate / cube; arrange 2 beds, valid | plate / cube (strict exit 3); arrange 2 beds, valid | G-code order same; arrange same order, positions differ | match |
| `mk4s-rotated` | mk4s | bar / cube; arrange 1 bed, valid | bar / cube (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `mk4s-mixed8` | mk4s | m1 / m2; arrange 2 beds, valid | m1 / m2 (strict exit 3); arrange 2 beds, valid | G-code order same; arrange same order, same positions | match |
| `c1-tall-first` | c1 | tower / base; arrange 1 bed, valid | tower / base (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, same positions | match |
| `c1-short-first` | c1 | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `c1-two-medium` | c1 | mid1 / mid2; arrange 1 bed, valid | mid1 / mid2 (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `c1-mixed10` | c1 | m1 / m2; arrange 2 beds, valid | m1 / m2 (strict exit 3); arrange 2 beds, valid | G-code order same; arrange different solution | match |
| `c1l-close` | c1l | A / B; arrange 1 bed, valid | A / B (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `c1l-tall-first` | c1l | tower / base; arrange 1 bed, valid | tower / base (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `xl-close` | xl | A / B; arrange 1 bed, valid | A / B (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `xl-tall-first` | xl | tower / base; arrange 1 bed, valid | tower / base (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `xl-mixed6` | xl | m1 / m2; arrange 1 bed, valid | m1 / m2 (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, same positions | match |
| `mini-tall-first` | mini | tower / base; arrange 1 bed, valid | tower / base (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `mini-close` | mini | A / B; arrange 1 bed, valid | A / B (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `mk39-tall-first` | mk39 | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange same order, same positions | match |
| `mk39-close` | mk39 | A / B; arrange 1 bed, valid | A / B (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `custom-close` | custom | A / B; arrange 1 bed, valid | A / B (strict exit 3); arrange 1 bed, valid | G-code order same; arrange different solution | match |
| `custom-far` | custom | none; arrange 1 bed, valid | none (strict exit 0); arrange 1 bed, valid | G-code order same; arrange different solution | match |
| `custom-tall-first` | custom | tall / short; arrange 1 bed, valid | tall / short (strict exit 3); arrange 1 bed, valid | G-code order same; arrange same order, positions differ | match |
| `custom-mixed6` | custom | m1 / m2; arrange 2 beds, valid | m1 / m2 (strict exit 3); arrange 1 bed, valid | G-code order same; arrange different solution | expected: arrange solver result; 3.0 fits all 6 objects on 1 bed, 2.9.7 used 2; both valid |
| `issue96-small-tree` | c1 | small-tree-1 / small-tree-base; arrange 2 beds, valid | none (strict exit 0); arrange 2 beds, valid | G-code order same on bed 0 (2.9.7 slice of bed 0 only); arrange same order, positions differ | **3.0 divergence → #707** |

All arranges are stable (run 1 = run 2) on both sides.

## Classification of the divergences

### 3.0 bug

**#96 bed 0** (`issue96-small-tree`): 2.9.7 reports `small-tree-1 / small-tree-base`. 3.0 reports no collision, and `--fail-on-sequential-collision` exits 0. Filed as **#707**. Narrowing it down (`experiments/`, `results/issue96-margin-scan.tsv`):
- The project format is not the cause. Neither is the Z offset in the build item, the object names or ids, nor the 2.x project config and model config. `experiments/repro96.py` keeps only the model file of bed 0, and 3.0 still reports no collision.
- Boxes and cylinders of the same size and position, and the same meshes with or without Z-centring, give the same verdict on both versions (`mkexp2.py` to `mkexp7.py`).
- Rounding the mesh vertices to 5 decimals, and changing nothing else, flips the 3.0 verdict to "collision". The 2.9.7 verdict does not change (`mkexp9.py`, `bs-round`).
- The margin scan moves the base in steps of 0.05 to 2 mm. The 3.0 boundary is 0.3 to 0.7 mm (X) and 0.7 to 1.5 mm (Y) closer to the tree than the 2.9.7 boundary.

So the layout is near the boundary, and 3.0 is less conservative than 2.9.7 there. Its verdict also depends on vertex coordinates at the 1e-5 mm level. The root cause is not identified; #707 lists the candidates.

**Update (#707, evidence `evidence/707/`):** the root cause is float noise, not a 3.0 regression. 2.9.7 and 3.0 compute the same hulls up to 8e-6 mm. That noise changes which vertices the decimation keeps on the nearly round base, and the decimated polygon moves by up to 0.6 mm. Both versions collide on only part of the noise seeds (12 of 20, and 7 of 10, at the given position); 2.9.7's report on this project was a lucky draw. The S3, S4 and S5 trees of epic #7 behave the same as master. The boundary difference in the scan above is the same noise, not a version difference. The fix on branch `epic/7-707-check-parity` reports the collision for all noise seeds. With the fix, V3 matches 2.9.7 on all 30 layouts (`evidence/707/results/v3-rerun/`).

### Expected (deliberate or benign)

- **Arrange positions.** Arrange positions differ between versions on many layouts, from 0.1 mm to a different packing, and once in bed count: `custom-mixed6` needs 2 beds on 2.9.7 and 1 bed on 3.0.
  - Both sides use the same libseqarrange solver with a time limit, so the exact solution is not deterministic across builds.
  - Every arrangement is valid, and stable between runs on the same side.
  - The per-bed print order agrees wherever the beds agree.
  - 3.0 packing all 6 objects on one valid bed is not a regression.
- **Exit codes.** 3.0 adds `--fail-on-sequential-collision` (exit 3) and fails a sequential arrange that cannot place everything (exit 4). The 2.9.7 CLI had neither; this is a decision of epic #7.
- **Gantry slices at the same height.** 3.0 keeps several gantry slices at one height, for example the second CORE One polygon at 23 mm; 2.9.7 used only the first one. This is deliberate (see `SequentialPrint.cpp`). It changed no verdict in this corpus.
- **Object names.** 2.9.7 names an object after the file when a plain 3MF has several build items for one mesh, or a single object: `mk4s-instances-*`, `mk4s-near-bed`. 3.0 uses the object's own name. This is cosmetic: the same instances collide, and the order matches.
- **The #96 project with printer and print profiles.** 3.0 slices the project as given only without profile options: with them it fails with "Some objects are not on any bed", which is the known #480. The 3.0 verdict of that row uses the project's own CORE One config. The minimal reproduction in #707 uses the profiles and gives the same 3.0 verdict.

### 2.9.7 defects (fixed or absent in 3.0)

- The 2.9.7 CLI never reports a sequential collision. It slices the colliding layouts silently.
- The 2.9.7 CLI segfaults (exit 139) on `--merge` of two or more STL files, with or without `--complete-objects`. So its own CLI arrange could not be compared (`*.cliarr.log`, every layout). It is also not the sequential arrange: 2.9.7 has that only in the desktop app.
- The 2.9.7 CLI segfaults (exit 139) after writing a complete G-code on 5 layouts as given: `c1-mixed10`, `custom-mixed6`, `xl-mixed6`, `mk4s-mixed8` and `mk4s-near-bed-plus`. The G-code ends with the full config block, so its order is used.

### Found on the way (3.0)

- **#708:** the 3.0 CLI aborts (exit 134, uncaught `RuntimeError`) on `--gcode-substitutions ""` or any value whose length is not a multiple of 4. 2.9.7 accepted the empty value and rejected the others with exit 1.

## Not compared

- **2.9.7 desktop spot check** (V3 design note). Not done: the driver calls the same 2.9.7 functions as the desktop app (`check_seq_conflict`, `SeqArrange`) and needs no display.
- **Exact arrange coordinates as a pass criterion.** The solver has a time limit. Positions are reported, but the criteria are validity, bed count, order and run-to-run stability.
- **The 2.9.7 CLI's own (non-sequential) arrange.** It crashes on `--merge`, see above.
- **The G-code of the 3.0 arranged beds against the 2.9.7 desktop export of the same beds.** Only the order and the outline positions were compared, not the full G-code.

## Reproduce

1. **Corpus.** Run `python3 tools/gen_corpus.py corpus`. Then run `tools/fetch_issue96.sh corpus`. It downloads `small-tree-2.zip` (https://github.com/user-attachments/files/24313042/small-tree-2.zip), checks its sha256 `797d4d270946dd17188fce26d4974b75143c0500f6ef35c3cb56a156576cb0a6` and runs `tools/add_issue96.py`. The #96 project is a permanent part of the corpus: every V3 re-run must include it.
2. **2.9.7 driver.** Build it from `version_2.9.7` with `tools/build297.sh` (see its header).
3. **2.9.7 configs.** Save the full 2.9.7 printer configs with `--save` and `--complete-objects`, one INI per printer key (see `tools/run297.sh`).
4. **2.9.7 run.** `P297=... SEQDRIVER=... RES297=<2.9.7 resources> CFG297=<configs> tools/run297.sh corpus out297`. The driver stage and the CLI stage can run on different machines (`STAGE=driver|gcode`).
5. **3.0 run.** `P30=<3.0 CLI> tools/run30.sh corpus out30`
6. **Compare.** `python3 tools/compare.py corpus out297 out30 summary.json table.md`

The `experiments/` scripts generate the #96 variants. `experiments/repro96.py` makes the minimal reproduction of #707.
