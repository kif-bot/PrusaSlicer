# #456 - review round 3 of PR #455: checked configuration at every entry point

Findings B1 to B4, S1 and S2 of the third review of PR #455, and a mutation test over every entry point. Fixed by the commits:
- "Config: Check hardware integers before narrowing them" (d0b50ed6f4): B2 (tool count), B3 (SLA), S2
- "Presets: Report external hardware the bundle cannot evaluate" (ce6fa8e2c2): B2 (vendor and technology lookups), feature types
- "Config: Create the preset of a project only from checked data" (dd501d6b95): B3, S1
- "Connect: Refuse a printer whose reported hardware cannot be used" (9dd3e497da): B1
- "PhysicalPrinter: Keep the stored printers which cannot be loaded" (3a53233942): B4
- "Tests: Mutate the hardware and project data of every entry point" (499dcf6fe2): the tests below

The design note addendum on epic #1 describes the structure (one checked value per entry point) and the invariants H9 to H12.

## Environment
- before: 97aa40191f (the PR head reviewed in round 3) with only `HwConfigMutationTests.cpp` of 499dcf6fe2 added. `reproducer/adapt-test-to-base.py` adapts two calls to the API of 97aa40191f. Linux x86_64, Release build with assertions made to throw by the test.
- after: 499dcf6fe2, same build configuration.

## How to reproduce
```sh
# focused tests of the review findings
cd <build dir>/src/slic3r-shared && ./slic3r-shared-tests "[HwConfigReview]"
# mutation test, continued in a new process after a case which aborts the process
reproducer/run-mutation.sh <build dir>/src/slic3r-shared/slic3r-shared-tests <output dir> src/slic3r-shared/test/data
reproducer/aggregate-mutation.py <output dir> "<label>" <prefix>    # <prefix>.md and <prefix>.json
reproducer/compare-mutation.py <before>.json <after>.json <prefix>   # cases.csv and transitions.md
```

## Focused tests (`before/focused-tests.txt`, `after/focused-tests.txt`)
| Test | before | after |
|---|---|---|
| Selecting a Connect printer whose feeder is not attached to its tool shows why (B1) | `material_slot_count()` assertion | refused: *The feeder at "0.0" is not attached to a slot of a feeder.* |
| Selecting a Connect printer which cannot be evaluated shows why (B2) | tool `255`: tool count assertion; unknown vendor: `map::at`; vendor without the technology: evaluator assertion | refused with the reason in each case |
| An SLA project with two tools is not loaded (B3) | 3MF: `vector::_M_range_check`, and the project is left behind; `--load`: the same exception | both: *An SLA printer has to have one tool and no feeder.* |
| A stored physical printer which cannot be loaded is kept and reported (B4) | the file is deleted | the file is kept byte for byte, and the reason is listed |
| A 3MF configuration which is not loaded reports why (S1) | *The loaded project is empty.* | *The feeder at "0.7.0" is not attached to a slot of a feeder.* |
| A feeder slot count beyond 32 bits is not narrowed (S2) | accepted as 5 slots (3MF and `--load`) | rejected |

before: 6 of 6 test cases fail (19 assertions). after: 6 of 6 pass (93 assertions).

## Mutation test (`mutation/`)
7545 cases over five printers (MK4, MK4 with MMU3, XL with five tools, CORE One INDX, SL1S) and four entry points (3MF project, `--load`, stored physical printer, Connect printer list and selection). Each case ends in an error reported to the user, a consistent completed path, or a defect. A defect is an assertion (also one reported as an ordinary error), an escaping exception, an aborted process, a project left behind by a failed load, or a stored file deleted, changed or not reported.

| | Cases | Reported | Completed | Defects |
|---|---|---|---|---|
| before (97aa40191f) | 7545 | 3143 | 3496 | **906** |
| after (499dcf6fe2) | 7545 | 4358 | 3187 | **0** |

`mutation/before.md` and `mutation/after.md` have the table per entry point and printer, and the defects by class. `mutation/cases.csv` lists every case with both outcomes. `mutation/transitions.md` counts the changes of outcome.

Defects before, by class:
- stored printer: 733 files deleted on startup (B4), and 1 process abort (`set_stored_colors()` assertion, SLA with a second tool, `mutation/crashes-before.txt`)
- 3MF and `--load`: 120 features of a wrong type, for example a boolean feature written as a string, which threw `Expr::EvalError` from a preset condition during installation, and in the 60 3MF cases left the half-loaded project behind (not in the review; fixed by H12); 4 SLA cases with an extra tool or a feeder that threw `vector::_M_range_check` (B3), 2 of them leaving the project behind
- Connect: 16 `material_slot_count()` assertions (B1), 7 tool count overflows (B2), 5 `map::at` and 4 evaluator assertions (B2), and 16 cases broken by the exception of the case before them

Changes of outcome that are not defects:
- completed before, reported after (318): 228 features of a wrong type (H12); 87 Connect printers which report a model but hardware that cannot be read, now refused with the reason instead of being selected as upload-only entries; 3 feeder slot counts of 2^32 + 5 (S2)
- reported before, completed after (5): 3MF projects whose hardware configuration has an empty `config_id`. 97aa40191f took an empty id as the mark of a legacy project and loaded an empty project; `--load` already accepted them.
- defect before, completed after (4): Connect cases that failed only because the case before them had thrown.

On 97aa40191f the 3MF case "SLA, feeder of 5 slots added to '0'" reads a vector at index 2^64 - 1. In this run it threw `vector::_M_range_check`; in two earlier runs it crashed the process with SIGSEGV.

The run continues by case name after an aborted process (`HW_CONFIG_MUTATION_DONE`), not by number: the SLA print preset that the application writes into a project has one condition in some processes and two in others, on both commits, so the number of cases can differ between processes. Both runs here enumerated the same 7545 cases.

## Full ctest (`after/ctest.txt`)
499dcf6fe2: 16 of 16 suites pass.
