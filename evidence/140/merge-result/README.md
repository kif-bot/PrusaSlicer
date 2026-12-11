# #140 merge-result

PR #831 head `62699b0582` merged locally with master `d61f8241ca` (merge `801ba225e8`, not pushed). Release build; the transcripts are in this directory.

- The scenario "A perimeter resting only on a part too thin to print overhangs": 6 assertions pass.
- `[Perimeters]`: 415 pass. `[Bridging]`: 234 pass (master gained the tests of #784).
- Full ctest: 21 of 22 suites pass. `slic3r-shared-tests` failed on one assertion, "Discovery stops a script at its limits and the scan goes on" (the Lua memory bomb hit the time limit first). This is the known flaky test #827, unrelated to this PR.
- `slic3r-shared-tests` re-run alone: it passes (`ctest-shared-rerun-on-merge-result.txt`).
