# #456 - review round 2 of PR #455: loaded hardware configuration as one unit

Findings 2, 3 and 4 of the second review of PR #455, and their siblings. Fixed by the commits:
- "Domain: Check the consistency of a hardware configuration" (1617ec31c0)
- "Config: Reject a hardware configuration which cannot be used" (56e33ab4ff)
- "Config: Load the hardware configuration written by every earlier version" (97aa40191f)

The design note addendum on epic #1 lists the invariants these commits check.

## Environment
- before: branch `epic/1-config-panic-errors` at 43c1fefdfd (the PR head reviewed in round 2), with only the new tests of this round applied. Linux x86_64, Release build.
- after: branch `epic/1-config-panic-errors` at 97aa40191f, same build configuration.
- `build/` is the Release build directory. Transcripts longer than 120 lines are shortened (`[...]`). The commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
cd <build dir>/src/slic3r-shared
reproducer/run-tests.sh ./slic3r-shared-tests <output dir>    # runs every reproducer of this round separately
```

## Result
- "HwPrinterConfig json with inconsistent tools is rejected" (findings 3 and 4, and addresses). before: 5 cases were accepted: a feeder not attached to a tool, a feeder attached to a missing slot, a feeder of 257 slots, the address `256` (truncated) and the address `0x`. after: all rejected.
- "HwPrinterConfig json with malformed nodes is rejected". before: all 5 cases threw out of `load_hw_config()` (`bad optional access`, `std::get: wrong index for variant`, JSON `type_error`). after: an error is returned.
- "A project configuration which cannot be used is rejected" (findings 3 and 4). before: all 5 projects loaded: several tools with a 2-slot feeder (this aborts in `serialize_as_legacy_config()`), a feeder without its parent feeder and a feeder at a missing slot (these abort in `MaterialIterator::from_slot_index()`), a feeder of 300 slots, and material database identifiers that are not one per material. after: all rejected.
- "A Connect HW config with a feeder not attached to a tool is not evaluated" (finding 3, Connect path). before: evaluated. after: rejected.
- "HwPrinterConfig json written by any version is loaded" (finding 2). An MK4S + MMU3 written in each of the eight layouts of the writer's history. before: 6 of 8 rejected (`'config_id' not present` for 2025-07/08, `'config_short_name' not present` for 2025-09 to 2026-03). after: each one loads with the tool, the 5-slot feeder at `0`, and the materials at `0.0` and `0.3`.
- Positive controls, passing before and after: "A loaded project configuration can be used" (`SelectedPreset::make()`, every material slot, `serialize_as_legacy_config()` for each supported layout), "HwPrinterConfig json roundtrip", and "Loading a project configuration checks its consistency".

Full `ctest` at 97aa40191f: 16/16 suites pass.

![Tests before/after](tests-before-after.png)
