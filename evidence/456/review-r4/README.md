# #456 - review round 4 of PR #455: three regressions of round 3, and the mutation oracle

Review round 4 of PR #455 (head 499dcf6fe2) found three regressions of the round 3 changes compared with the base, and asked for a stricter mutation oracle and a faster default test run. Fixed by the commits:
- "Connect: Never treat a rejected printer as compatible" (8ea9915c0c): finding 1. A Connect printer whose hardware was rejected by the evaluation was compatible with any printer configuration in the automatic selection (refreshing the printer list, opening a project, restoring the remembered printer).
- "Connect: Use a printer whose hardware cannot be read for uploads again" (d1147104f8): finding 2. A Connect printer whose hardware cannot be read (for example tool features reported as null) but which reports the model and counts of the current printer is selected for uploads again: the current printer profile is kept, its hardware is never applied, and a warning says why. The comparison is the one the upload to Connect uses (`connect_printer_matches()`).
- "PhysicalPrinter: Keep a stored printer file unless it can be renamed" (be8256e7d5): finding 3. A loaded printer file stored under another name (for example `<uuid>.bak`) is renamed to `<uuid>.json` with one rename, only when nothing of that name exists. It is never rewritten, so a failed write can no longer delete the only readable copy.
- "Tests: Pin the outcome of the hardware mutation cases" (a2367d0cbb): the oracle and the test split below.

## Environment
- before: 499dcf6fe2 (the PR head reviewed in round 4) with `HwConfigMutationTests.cpp` and `CLIExitCodeTests.cpp` of a2367d0cbb added unchanged. Linux x86_64, Release build, assertions made to throw by the test.
- after: a2367d0cbb, same build configuration.

## How to reproduce
```sh
cd <build dir>/../src/slic3r-shared    # the tests read src/slic3r-shared/test/data
<build dir>/src/slic3r-shared/slic3r-shared-tests "[HwConfigMutation]" --durations yes      # default run
<build dir>/src/slic3r-shared/slic3r-shared-tests "[HwConfigMutationExhaustive]"            # hidden matrix
<build dir>/src/slic3r-app-cli/slic3r-app-cli-tests "CLI loads a configuration file only with hardware that can be used"
```

## Default run (`before/pinned-tests.txt`, `after/pinned-tests.txt`)
| Test | before (499dcf6fe2) | after |
|---|---|---|
| Pinned Connect printers end as expected when selected and when remembered (findings 1, 2) | fails: a project which remembers a rejected printer keeps it (MMU3 feeder at "0.0", a model without a local definition, unknown vendor, vendor without the technology), and one whose unreadable hardware belongs to another printer too; the matching printer with unreadable tool features is refused | passes: rejected printers are refused and not kept, the matching one is selected for uploads with a warning and the current printer profile |
| A stored physical printer file is renamed only when nothing is in the way (finding 3) | fails: with a directory in place of `<uuid>.json` (the write fails) and with an existing `<uuid>.json`, `<uuid>.bak` is deleted; alone, it is rewritten | passes: renamed byte for byte, or kept |
| Pinned project configurations of a 3MF and of --load end as expected | passes | passes |
| Pinned stored physical printers end as expected | passes | passes |
| The six `[HwConfigReview]` cases of round 3 | pass | pass |

before: 2 of 10 test cases fail (11 assertions). after: 10 of 10 pass (607 assertions), in about 9 s of test time.

`slic3r-app-cli-tests` "CLI loads a configuration file only with hardware that can be used" (`before/cli-test.txt`, `after/cli-test.txt`) runs `--load` with a saved configuration file and with one whose tool count does not match its tools. It passes on both commits; it was asked for as coverage of the actual CLI path, not as a reproducer.

## Mutation oracle
- A refusal without a diagnostic is a defect (the stored printer and Connect drivers no longer report "not selected" themselves, also not after a timeout).
- A completed path records the selected physical printer and printer configuration; the pinned controls require them.
- A Connect printer whose hardware cannot be used may be used for uploads only: hardware that cannot be read (not rejected by the evaluation), the model and counts of the current printer as the upload to Connect compares them, and the printer configuration unchanged.
- New driver: Connect reports the printer, and a project which remembers it is opened (automatic selection).

## Exhaustive matrix (`mutation/`)
Hidden from the default run, run once on a2367d0cbb in a single process: 8238 cases (the 7545 of round 3 plus the automatic Connect selection), 0 defects, 1554 s, no process abort. `mutation/exhaustive-after-summary.txt` has the counts per entry point and printer, `mutation/exhaustive-after-cases.tsv` every case with its outcome.

The only case where explicit and automatic Connect selection end differently is "MMU3, tool '0' duplicated at '0.0'": the hardware is read and evaluated, explicit selection finds no local printer profile and says so, and the automatic selection compares the model and the tools only, as on the base.

## Full ctest (`after/ctest.txt`)
a2367d0cbb: 16 of 16 suites pass. `slic3r-shared-tests` took 140 s in the parallel run on a loaded machine (1642 s on 499dcf6fe2 with the matrix in the default run).
