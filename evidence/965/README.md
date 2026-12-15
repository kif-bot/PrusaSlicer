# #965: CLI G-code encoding for a printer without binary G-code support

This folder checks the fix for #965 on the branch `fix/965-cli-binary-gcode`:

- the new tests fail on master and pass on the fix;
- the full test suite passes on the fix;
- the issue cases run on master, on the fix and on PrusaSlicer 2.9.7.

All inputs are a generated 20 mm cube (`scripts/cube.py`). No reporter file is used.

## States

| State | Source |
|---|---|
| master | `387bb12c3e`. The CLI test file is from the fix head, so the new CLI tests run against the old code. |
| fix | head `b991e7528b` (on `387bb12c3e`) |
| 2.9.7 | public tag `version_2.9.7`, Release build, its bundled `PrusaResearch.ini` |

- The 3.0 states are Release builds (`results/build_type.txt`) in one build tree.
- The job image has no git. The two states are the files of `scripts/files.txt`, put in place by the job. `results/files_base.sha256` and `results/files_head.sha256` give their hashes. The head hashes equal the blobs of `b991e7528b`.
- The rest of the tree is `387bb12c3e`: the branch changes only these six files.

## Jobs

1. `scripts/job.sh`:
   - master: built the CLI tests and the CLI, ran the four new CLI test cases one by one, and ran the issue cases (`scripts/repro30.sh`);
   - fix: started the full build.

   The node's out-of-memory daemon killed the job during the fix build, because of memory pressure from other jobs on the node. The master stage had finished.
2. `scripts/job_head.sh`: same tree, so the build continued incrementally. It then ran:
   - the six new test cases one by one;
   - the full `ctest -j4 --timeout 1800` with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`;
   - the issue cases on the fix and on 2.9.7.
3. `scripts/job_rerun.sh`: no build (`results/ninja_dry_run_before_rerun.txt`: "no work to do"). It reran:
   - the two suites that hit the 1800 s timeout, with a 5400 s timeout;
   - the issue cases, with the fixed scripts (see "Script corrections").

## Tests

New test cases, one by one (`results/tests_base.txt`, `results/tests_head.txt`):

| Test case | master | fix |
|---|---|---|
| CLI encodes the G-code by the name of the output | **fails** (3 assertions) | passes |
| CLI writes an ASCII G-code by a name format with the ASCII G-code extension (issue case c) | passes | passes |
| CLI writes an ASCII G-code for a printer without binary G-code support (cases a, b1, b2) | **fails** (5 assertions) | passes |
| CLI refuses --output with a binary G-code extension for a printer without binary G-code support (one bed, two beds) | **fails** (7 assertions) | passes |
| A G-code for a printer without binary G-code support gets the ASCII G-code extension (helper) | new API, not built on master | passes |
| The output file name follows the binary G-code support of the printer (name parser) | new API, not built on master | passes |

The failed assertions on master are in `results/tests_base_failures.txt`. In summary, master:

- writes binary G-code under `.gcode` and names a G-code `.bgcode` for a printer without support;
- exits 0 and writes the file for `-o x.bgcode`.

Full suite on the fix:

- `results/ctest_head.txt`: 20 of 22 suites passed. `slic3r-app-cli-tests` and `slic3r-shared-tests` hit the 1800 s timeout without a failed assertion in their output. The node load average was 130–165 on 32 threads.
- `results/ctest_rerun_head.txt`: both suites passed with a 5400 s timeout, in 2683 s and 2435 s.

So all 22 suites pass.

## Issue cases

MK3S profiles (`binary_gcode` off) unless stated. Each case runs in an empty directory; `<dir>` is that directory. `results/summary.md` is made by `scripts/summarize.py` from `results/runs_*.jsonl`:

| case | arguments | master | fix | 2.9.7 |
|---|---|---|---|---|
| a | MK3S, `--no-binary-gcode --output-filename-format job.bgcode -o a.gcode` | binary `a.gcode` | ASCII `a.gcode` | ASCII `a.gcode` |
| a_dir | MK3S, `--no-binary-gcode --output-filename-format job.bgcode -o <dir>` | binary `job.bgcode` | ASCII `job.gcode` | ASCII `job.gcode` |
| b1 | project saved with `binary_gcode` off and the name format `{input_filename_base}.bgcode`, `-o <dir>` | binary `cube.bgcode` | ASCII `cube.gcode` | ASCII `cube.gcode` |
| b2 | the same project with `--no-binary-gcode`, `-o <dir>` | binary `cube.bgcode` | ASCII `cube.gcode` | ASCII `cube.gcode` |
| c | MK3S, `--binary-gcode --output-filename-format job.gcode -o <dir>` | ASCII `job.gcode` | ASCII `job.gcode` | binary `job.bgcode` |
| q2 | MK3S, `--no-binary-gcode --output-filename-format job.gcode -o x.bgcode` | ASCII `x.bgcode` | exit 1, no file | ASCII `x.bgcode` |
| q2_upper | MK3S stock profiles, `-o x.BGCODE` | ASCII `x.BGCODE` | exit 1, no file | ASCII `x.BGCODE` |
| on_o_bg | MK3S, `--binary-gcode --output-filename-format job.gcode -o x.bgcode` | ASCII `x.bgcode` | binary `x.bgcode` | binary `x.bgcode` |
| on_o_g | MK3S, `--binary-gcode --output-filename-format job.bgcode -o x.gcode` | binary `x.gcode` | ASCII `x.gcode` | binary `x.gcode` |
| mk3s_stock | MK3S stock profiles (`binary_gcode` off), `-o <dir>` | ASCII `cube_0.2mm_PLA_MK3S_25m.gcode` | ASCII `cube_0.2mm_PLA_MK3S_25m.gcode` | ASCII `cube_0.2mm_PLA_MK3S_25m.gcode` |
| mk4s_stock | MK4S stock profiles (`binary_gcode` on), `-o <dir>` | not run | ASCII `cube_0.2mm_PLA_MK4S_13m.gcode` | binary `cube_0.4n_0.2mm_PLA_MK4S_13m.bgcode` |

Encoding is by the first 4 bytes (`GCDE` = binary G-code).

- **Cases a, a_dir, b1, b2:** fixed. The fix gives what 2.9.7 gives.
- **q2, q2_upper:** the fix refuses with exit code 1 and writes no file (owner decision, Q2). The message names the file and the printer (`results/q2_messages_head.txt`):

  > The output file out/head/repro2/q2/x.bgcode is a binary G-code, but the printer Prusa MK3S & MK3S+ 0.4 does not support binary G-code. Name the output with the .gcode extension, or give --binary-gcode if the printer reads binary G-code.

  2.9.7 writes ASCII G-code under `.bgcode`.
- **on_o_bg, on_o_g:** with an explicit `-o x.gcode` / `x.bgcode`, the fix encodes by that extension, so the name always matches the data. Master kept the encoding of the name format. 2.9.7 encodes by `binary_gcode`, so it writes binary G-code under `.gcode` in on_o_g.
- **c, mk4s_stock (known parity gap, not changed by the fix):** with binary G-code support and a `.gcode` name format, 3.0 writes ASCII G-code. 2.9.7 swaps the extension to `.bgcode` and writes binary. The shipped MK4S profiles have such a name format, so `mk4s_stock` differs from 2.9.7 by default (owner decision Q1: the name format extension decides). This is tracked in a follow-up issue.

## Profiles

- **3.0:** the G-code of every 3.0 run names the printer model it was sliced for (`printer_model` in `results/runs_head.jsonl`: MK3S, and MK4S for `mk4s_stock`).
  - MK3S: `Prusa MK3S & MK3S+ 0.4`, `0.20mm QUALITY @MK3 0.4`, `Generic PLA@MK2.5_MK3 0.4`.
  - MK4S: `Prusa MK4S 0.4 HF`, `0.20mm STRUCTURAL @MK4S 0.4HF`, `Generic PLA@MK4S HF0.4@MK4S 0.4`. The query output of the run lists these.
- **2.9.7:** the datadir installs the models with the `model:` prefix (`model:MK3S = 0.4`, `model:MK4S = 0.4`). `results/profiles_297.txt` (from `--save`) shows:
  - `printer_settings_id = Original Prusa i3 MK3S & MK3S+`, `binary_gcode = 0`;
  - `printer_settings_id = Original Prusa MK4S 0.4 nozzle`, `binary_gcode = 1`, with a name format ending in `.gcode`.

  The G-code of the 2.9.7 cases from the STL names `printer_model` MK3S or MK4S.
- **Caveat, 2.9.7 b1/b2:** the 3MF that the 2.9.7 CLI exports carries `binary_gcode = 0` and the name format, and the result is named `cube.gcode` from it. But the slice of that 3MF has empty preset names and the default 200 x 200 mm bed (`printer_model` empty). The encoding and the name are still the point of these cases.

## Script corrections

The published scripts are the final versions. The runs differ as follows:

- **Master issue cases (`results/runs_master.jsonl`).** These ran with the first `repro30.sh` and `report.py`:
  - `report.py` was passed `$?` after a command substitution in the same command, so every exit code was recorded as 0. The master exit codes are therefore not given (`exit: null`). The files written and their encoding are valid.
  - The first `repro30.sh` used the MK4S printer profile name `Prusa MK4S 0.4`, which 3.0 does not know, so `mk4s_stock` was not run on master (removed from that file).
  - The master build was replaced by the fix build, so these were not rerun.
- **Fix and 2.9.7 cases.** `results/runs_head.jsonl` and `results/runs_297.jsonl` are the reruns with the fixed scripts (`job_rerun.sh`):
  - the exit code is read first;
  - the MK4S profiles are named exactly;
  - the 2.9.7 MK4S filament is `Generic PLA @MK4S` (the first run's `Generic PLA @PG` is not compatible with the MK4S).

  The first fix and 2.9.7 runs gave the same files and encodings for every case they could run. The one exception is the name of the fix's `mk4s_stock` G-code: that first run picked other MK4S print and filament profiles, so the print time in the name was 14m instead of 13m (ASCII both times).

## Reproduce

Run from the root of a 3.0 tree at `b991e7528b`, with `scripts/` placed at `e965/` and the build directory at `/build`. Prepare `e965/base/` and `e965/head/` as described in `scripts/job.sh`, and `PREFIX` = the dependency prefix. The 2.9.7 cases need a 2.9.7 binary with its `resources/` next to it, and its `PrusaResearch.ini`:

```
bash e965/job.sh          # master stage, then the fix build and checks
bash e965/job_rerun.sh    # the reruns
```
