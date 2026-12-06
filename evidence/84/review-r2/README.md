# E04 review round 2 (PR #471)

Before: 1fef34a6fb (head reviewed in round 2). After: 1245e3f071. Linux, Release build, Ubuntu 26.04 container.

## Unit tests on the reviewed head
`before/review-r2-FileOpen.cpp` and `before/review-r2-AppInstance.cpp` are the `FileOpeningInteractorTests.cpp` and `AppInstanceUtilsTests.cpp` of 1fef34a6fb with `[R2]` cases added. They use only the API of that head. The AppInstance cases run the sender's own `forwarded_inputs()` and `compose_message_json()` and the receiver's `parse_message_json()` and `sort_forwarded_inputs()` of that head. Result: `before/review-r2-tests.log`, 6 of 6 cases fail (11 of 23 assertions):

| Finding | Case | On 1fef34a6fb |
|---|---|---|
| 1 | `part-<FF>.stl` forwarded next to an existing `part-<U+FFFD>.stl` | the JSON encoder replaces the byte, the receiver opens `part-<U+FFFD>.stl` |
| 2 | sender in a deleted directory asks for `part.stl`, the receiver's directory has one | the relative entry is sent and the receiver opens its own `part.stl` |
| 3 | another tab is selected while `project.3mf` loads | the original tab is removed |
| 4 | a settings-only project opened from a ZIP (no objects, no file path), then `project.3mf` from outside | the project from the ZIP counts as disposable and is replaced |
| 5 | `project.3mf parts.zip` from outside | the 3MF does not open as the project: the selected tab has no file and one object, and there are 2 tabs instead of 1 |
| new | `part-<FF>.stl` on the command line | the file opens, and storing the project (the backup job does it) throws `type_error.316` |

The same scenarios are in the new tests on the head, which pass: `after/tests-review-r2.log` (`[FileOpen]`, `[AppInstance]`, `[OpenRequestQueue]`: 52 cases, 452 assertions). Full `ctest`: `after/ctest.log`, 15/15 passed.

## Second instance, GUI (Linux, D-Bus)
`reproducer/run-forward-r2.sh OUT CASE` starts the app headless with the in-app test server, then a second instance with `--single-instance` in the same D-Bus session, also with the test server, so a second instance that does not exit can be inspected. `first-*` is the instance that ran first, `second-*` the second one when it started on its own. Summaries: `before/gui-forward.txt`, `after/gui-forward.txt`.

| Case | Before (1fef34a6fb) | After |
|---|---|---|
| `collision`: both in a directory with `part-<FF>.stl` (20 mm cube) and `part-<U+FFFD>.stl` (30 mm cube), the second asks for `part-<FF>.stl` | the first instance opens `part-<U+FFFD>.stl`, the 30 mm cube (`before/gui/collision/first-canvas.png`) | nothing is forwarded, the first instance opens nothing. The second starts on its own and reports "This file can't be opened, its name is not valid UTF-8: part-_.stl" (`after/gui/collision/second-canvas.png`) |
| `deleted-cwd`: the first in `dir-a` (has `part.stl`), the second in a deleted `dir-b` asks for `part.stl` | the second instance aborts at startup (`boost::filesystem::current_path`, `before/gui/deleted-cwd/second-log-excerpt.txt`); the forwarding defect is shown by the unit case of finding 2 | the first instance opens nothing. The second starts on its own and reports "This file can't be opened, it does not exist: part.stl" |
| `no-receiver`: the lock is held, no listener on D-Bus | the second instance exits, nothing opens | the second instance starts on its own and imports `part.stl` |

In the `collision` case wxWidgets shows its own warning before the application starts ("Command line argument 3 couldn't be converted to Unicode and will be ignored", `after/gui/collision/second-startup.png`); the reproducer closes it. That warning is not new. The welcome dialog of the fresh profile stays open in the screenshots.

## Not run
Windows (`WM_COPYDATA` delivery check) and macOS: no such machine is available. The macOS sender gets no receipt and is unchanged in behaviour.
