# #452 - review round 2 of PR #455: empty nozzle value in a legacy 3MF

Finding 1 of the second review of PR #455. Fixed by the commit "Legacy: Treat an empty nozzle value of a 3MF as missing" (13ce6dc258).

## Environment
- before: branch `epic/1-config-panic-errors` at 43c1fefdfd (the PR head reviewed in round 2), with only the new tests of this round applied. Linux x86_64, Release build.
- after: branch `epic/1-config-panic-errors` at 97aa40191f, same build configuration.
- `build/` is the Release build directory.

## How to reproduce
```sh
cd <build dir>/src/slic3r-shared
reproducer/run-tests.sh ./slic3r-shared-tests <output dir>    # runs every reproducer of this round separately
```

## Result
"Legacy 3MF with an empty nozzle value has no nozzle value of any tool": the test rewrites `fdm_roundtrip1.3mf` with `; nozzle_diameter = ` (and, in a second run, with `; nozzle_high_flow = `), then loads it through `load_3mf_legacy()`.
- before: the metadata extraction calls `get_at(0)` on the empty vector. In Release this reads `front()` of the empty vector, and each tool gets a value from stale memory (`!true`, so every tool has a value). In debug builds the `assert` in `get_at()` fires.
- after: no tool has a nozzle diameter or a high flow value, the same as when the key is missing.

![Tests before/after](tests-before-after.png)
