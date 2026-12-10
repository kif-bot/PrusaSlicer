# #687 merge-result check (review round 4)

PR head `a22167d770`, rebased onto master `80209e5523`: the branch was built on master `80209e5523` (with #663, #686, #668 and #689). The build tree `77e674c6a8` is the same as `git merge-tree 80209e5523 a22167d770`. The range-diff of the rebase shows all 4 commits unchanged.

Commit 4 (`a22167d770`) is new since round 3. #663 made a wipe set the extra length on restart (`GCodeWriter::retracted_by_wipe()`), so a wipe during the end-of-print retraction brought back the extra length that #687 removes for the last tool. `Wipe::wipe()` and `retracted_by_wipe()` now take `restart` from `Retraction::EndOfPrint`.

| file | content |
|---|---|
| `ctest.txt` | full ctest of the merge result: 22/22 |
| `tests.txt` | `[retraction]`, `[PressureAdvance]`, `[Multi]` and `[AvoidCrossingPerimeters]` all pass. The new section "The last tool keeps no extra length on restart after a wipe" fails with the sources of commit 3 (without the wipe fix): the end G-code sees 0.5 instead of 0 |
| `corpus-summary.txt`, `corpus.diff`, `endretract.txt` | `../corpus.sh` and `../compare.sh`, merge result vs master `80209e5523`. They are the same as the round 3 evidence against `9aad4e85e6` (`../corpus-summary.txt`, `../endretract.txt`): the last tool ends at the parking length (20 mm on the XL), and the MK4 is unchanged |

Master then moved to `93a26be07b` (#647). It shares no file with this PR, and its only CMake change is in `src/slic3r-shared`. `git merge-tree 93a26be07b a22167d770` is clean.
