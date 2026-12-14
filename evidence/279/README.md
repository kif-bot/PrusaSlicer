# #279: where the Clipper split cost goes in real slicing

Profiling of the base build (master + the #278 fix, PR #957 head `fef9d9208d`), no code change.
Question: how much of the slicing time is spent in the bundled Clipper `JoinCommonEdges` split
(`UpdateOutPtIdxs` relabel + `Poly2ContainsPoly1` containment) and in `FixupFirstLefts*`, the
parts that grow quadratically on the dense touching grid of the triage.

## Method

- `perf` and `gdb` are not available in the build container, so the counters come from a
  **job-only instrumentation patch**, `scripts/instr279.job-only.patch`. The job applies it to
  `bundled_deps/clipper/src/clipper.cpp` before the build and reverts it on exit; it was never
  committed and is not proposed. It adds per-thread CPU timers (`CLOCK_THREAD_CPUTIME_ID`)
  around `ClipperBase::ExecuteInternal`, `JoinCommonEdges`, the split's `UpdateOutPtIdxs` and
  `Poly2ContainsPoly1`, `FixupFirstLefts1/2/3` and `DoSimplePolygons`, and records a
  `backtrace()` for every `JoinCommonEdges` call above 0.1 ms (resolved offline with `nm -C`,
  `scripts/resolve279.py`). The `.z` files are the same counters for the Z-carrying Clipper
  instance (`ClipperLib_Z`).
- Release build (`-O3 -DNDEBUG`, `results/build_type.txt`), launcher hash
  `results/launcher.sha256`, #278 fix present (`results/fix278_present.txt`).
- One job, 8 CPUs, 20 GB memory cap; every case bounded (900 s timeout, 24 GB address-space
  limit), elapsed time and peak RSS in `results/runs.jsonl`. No case timed out or ran out of memory.
- Cases (`scripts/cases279p.txt`): the generated dense touching grids of the triage
  (`scripts/gen_models.py`, hashes in `results/models.sha256`) with sparse gyroid infill every
  2 layers and 2 perimeters, plus 5 ordinary cases of the #278 corpus as a control.
  `c-i162-thinwalls` was run twice by the case loop (its own config first, exit 1, then the
  fallback); the table uses the successful run.
- Percentages are of the process CPU time (all threads), summed over the run.

## Results

| case | wall s | peak RSS MB | process CPU s | Clipper 2D / Z % | JoinCommonEdges 2D / Z % | split relabel % | split containment % | FixupFirstLefts % | splits | top callers |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| p-posts-32 | 3.48 | 1132 | 10.733 | 3.02 / 0.28 | 0.36 / 0.03 | 0.0 | 0.0 | 0.01 | 991 | `slice_mesh_ex`, `PrintObject::detect_surfaces_type` |
| p-posts-64 | 7.41 | 1399 | 20.664 | 6.55 / 0.66 | 0.71 / 0.05 | 0.01 | 0.01 | 0.00 | 3979 | `PrintObject::detect_surfaces_type` |
| p-posts-96 | 16.73 | 1793 | 45.231 | 7.65 / 0.84 | 0.79 / 0.06 | 0.03 | 0.02 | 0.01 | 9105 | `PrintObject::detect_surfaces_type`, `slice_mesh_ex` |
| p-posts-96-rot | 24.53 | 1952 | 76.114 | 31.56 / 5.44 | 0.42 / 0.03 | 0.0 | 0.0 | 0.00 | 635 | `PrintObject::detect_surfaces_type` |
| p-logpile-32 | 7.99 | 1153 | 107.085 | 0.31 / 0.01 | 0.04 / 0.0 | 0.0 | 0.01 | 0.00 | 13741 | `PrintObject::detect_surfaces_type`, `PrintObject::discover_vertical_shells` |
| p-logpile-64 | 16.94 | 1524 | 147.502 | 1.24 / 0.02 | 0.19 / 0.0 | 0.03 | 0.02 | 0.00 | 55787 | `PrintObject::detect_surfaces_type`, `PrintObject::discover_vertical_shells` |
| p-logpile-96 | 23.52 | 1848 | 250.465 | 2.81 / 0.03 | 0.45 / 0.0 | 0.06 | 0.04 | 0.01 | 125577 | `PrintObject::detect_surfaces_type`, `PrintObject::discover_vertical_shells` |
| c-i157-honeycomb-retract | 6.13 | 1295 | 21.592 | 4.26 / 0.47 | 0.16 / 0.01 | 0.01 | 0.02 | 0.00 | 8795 | `PrintObject::detect_surfaces_type`, `PrintObject::discover_vertical_shells`, `split_solid_over_bridges` |
| c-i162-thinwalls | 2.35 | 937 | 4.375 | 0.11 / 0.0 | 0.0 / 0.0 | 0.0 | 0.0 | 0.00 | 10 | - |
| c-frog-legs-organic | 3.71 | 1110 | 9.35 | 6.0 / 0.1 | 0.12 / 0.0 | 0.0 | 0.01 | 0.00 | 1629 | `PrintObject::detect_surfaces_type`, `Arachne::WallToolPaths::separateOutInnerContour`, `PrintObject::bridge_over_infill` |
| c-g-ring-overhang | 2.3 | 1020 | 6.404 | 1.7 / 0.09 | 0.05 / 0.0 | 0.0 | 0.0 | 0.00 | 676 | `PrintObject::detect_surfaces_type` |
| c-hooks-w1.5 | 2.2 | 1076 | 5.663 | 1.92 / 0.3 | 0.04 / 0.0 | 0.0 | 0.0 | 0.00 | 1035 | `PrintObject::detect_surfaces_type` |

"Clipper" is all of `ExecuteInternal` (every Clipper operation); "split relabel/containment"
are the two parts of the `JoinCommonEdges` split; "top callers" are the first `libslic3r`
frames of the recorded slow `JoinCommonEdges` stacks. Raw counters: `results/*.prof.txt`,
per-case summaries: `results/*.summary.json`.

Largest share of the quadratic parts in any case: `JoinCommonEdges` **0.85 %** of CPU
(`p-posts-96`, 2D + Z), of which the split relabel + containment is **0.05 %**;
`FixupFirstLefts*` at most **0.01 %**. The 0.1 deg rotated grid (`p-posts-96-rot`) spends 37 %
in Clipper, but in 1.75 M ordinary small operations, not in the split.

## Standalone grid (the ratio test construction)

`grid/grid279.cpp` times the dense touching grid of the proposed ratio test directly on the
bundled Clipper, the way `ClipperUtils::diff_ex()` does it (difference into Paths, then a union
into a PolyTree), best of 3, Release `-O3`:

| grid | time s |
|---|---:|
| 32 | 0.014 |
| 64 | 0.26 |
| 96 | 2.31 |

Ratio 96/64 = **8.8** (linear would be 2.25, quadratic 5.1). On the 96 grid there are 8836
splits, the relabel visits 211 M points and the containment test visits 215 M edges; with the
instrumentation (`grid/grid279-instrumented.prof.txt`, all three sizes, 3 repetitions each), `JoinCommonEdges` is 97 % of the time, split relabel 48 %, containment 48 %.

Variants of the same harness (timing experiments only, not proposed):

- an exact edge index for `FixupFirstLefts`: ratio 8.6 (no gain; `FixupFirstLefts` is not the
  cost on this path);
- containment tests skipped (incorrect, timing only): ratio 9.4.

## Conclusion

The quadratic behaviour is real in the standalone kernel (the dense grid), but in real slicing
of the same kind of geometry the `JoinCommonEdges` split and `FixupFirstLefts` together stay
below 1 % of CPU (at most 0.85 %), and well below 0.1 % on the ordinary corpus cases. The slicing
time of the dense cases is spent elsewhere (infill, perimeters, many small Clipper operations).
A kernel change would not measurably change slicing time.

## Reproduce

```
python3 -B scripts/gen_models.py models
bash scripts/job_279p.sh        # applies the job-only patch, builds, runs the cases, reverts
```
