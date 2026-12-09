# #668 merge-result check

Before the merge, the head `e8d6f98683` (based on `9aad4e85e6`) was built fresh on master
`69061cd24c`. The build tree was `34057ac184`, the same tree as `git merge-tree 69061cd24c e8d6f98683`.
All 9 commits rebased unchanged.

| file | content |
|---|---|
| `ctest.txt` | full ctest of the merge result: 22/22 suites passed |
| `tests.txt` | `fff_print_tests` `[PressureAdvance]` (10 cases), `[retraction]` (9) and `[AvoidCrossingPerimeters]` (3): all pass |
| `corpus-summary.txt` | the corpus of `../corpus.sh`, head vs master `69061cd24c`, compared with `../compare.sh`. It is the same, line for line, as `../corpus-summary.txt` against `9aad4e85e6` |

Master then moved to `b0a255520a` (#674). That merge shares no file with this PR, and its CMake
change only adds its own sources. `git merge-tree b0a255520a e8d6f98683` is clean (tree `09915ddb10`).
