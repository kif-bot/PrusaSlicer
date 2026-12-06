# E04 review round 3 (PR #471)

Before: 1245e3f071 (head reviewed in round 3). After: the round-3 fixes on top of it. Linux, Release build, Ubuntu 26.04 container.

| Finding | Classification | Answer |
|---|---|---|
| 1 Windows drive-relative `D:part.stl` | regression of the PR | fixed: `absolute_input_path()`, `GetFullPathNameW()` for drive- and root-relative paths |
| 2 Linux drop of a non-UTF-8 name (wxGTK Latin-1 fallback) | pre-existing | follow-up #482 |
| 3 fallback instance drops the next launch's files | regression of the PR | fixed by removing the fallback: the second instance shows which files it could not hand over, and exits |
| 4 `../part.stl` from a directory with an invalid name | regression of the PR | fixed: the UTF-8 rule applies to the path the file system resolves |
| 5 Windows unpaired surrogate aborts in CLI11 | pre-existing | follow-up #483 |
| 6 archive model in an extra tab | regression of the PR | fixed: `OpenFilesOptions::replace_disposable` |

The part of finding 3 that is not caused by the PR (a receiver that is found but not primary drops the files; Windows does not check `SendMessage`; macOS has no receipt) is follow-up #484.

## Unit tests on the reviewed head
`before/review-r3-AppInstance.cpp` is the `AppInstanceUtilsTests.cpp` of 1245e3f071 with one `[R4]` case for finding 4, written against that head's API (`resolve_forwarded_inputs()`). The new `FileOpeningInteractorTests.cpp` of the head compiles there unchanged. Result: `before/review-r3-tests.log`, 3 of 3 cases fail (8 of 24 assertions):

| Finding | Case | On 1245e3f071 |
|---|---|---|
| 4 (sender) | `../part.stl` given in `dir-<FF>` | rejected, nothing forwarded |
| 4 (startup) | `paths_from_command_line names a file by its valid name` | `../part.stl` is skipped as an invalid name |
| 6 | `open_external adds the model of an archive to the selected project` | 3 tabs: the part opens in a new one instead of the tab selected during the extraction |

On the head: `after/tests-review-r3.log` (`[FileOpen]`, `[AppInstance]`, `[OpenRequestQueue]`: 55 cases, 483 assertions, all pass). Full `ctest`: `after/ctest.log`, 15/15 passed.

Finding 1 has a Windows-only case (`Drive and root relative paths resolve as Windows opens them`). Boost.Filesystem parses drive letters only in its Windows build; on Linux `D:part.stl` is an ordinary file name, and the Linux case checks that it stays one. The Windows case was not built: no Windows machine is available.

## Second instances, GUI (Linux, D-Bus)
`reproducer/run-forward-r4.sh OUT CASE` starts the app headless with the in-app test server, then second (and third) instances with `--single-instance` in the same D-Bus session, each with the test server too, so an instance that does not exit can be inspected. The cases run under `/tmp/r4/CASE`, which is the path the message box shows. A message box titled "PrusaSlicer" is captured (`*-message.png`) and closed. Summaries: `before/gui-forward.txt`, `after/gui-forward.txt`.

| Case | Before (1245e3f071) | After |
|---|---|---|
| `no-receiver`: lock held, nobody listens; second asks for `part.stl`, then a third for `other.stl` | the second starts on its own and imports `part.stl`. It takes the D-Bus name, so the third sends `other.stl` to it and exits; the second receives it and drops it, being secondary (`before/gui/no-receiver/second-canvas.png`: only `part.stl`) | the second shows "the running instance did not receive it" for `part.stl` and exits; the third does the same for `other.stl` (`after/gui/no-receiver/*-message.png`). No instance is left that could swallow a file |
| `collision`: second asks for `part-<FF>.stl` | the second starts on its own; here it stays behind wxWidgets' own warning about the argument (the round-2 run shows the rest) | the second shows "part-\377.stl (the name is not valid UTF-8)" and exits; the first opens nothing |
| `deleted-cwd`: second in a deleted directory asks for `part.stl` | the second starts on its own and reports "does not exist: part.stl" | the second shows "part.stl (the directory it was given in no longer exists)" and exits; the first opens nothing |
| `dotdot`: second in `dir-<FF>` asks for `../part.stl` | not forwarded; the second starts on its own and reports "its name is not valid UTF-8: part.stl" | forwarded as the resolved valid path; the first instance imports `part.stl` |
| `normal`: second asks for `part.stl` | the first imports it | unchanged |

The message box is shown before the application starts: wxWidgets is initialised only for it, with the program name as the only argument, so its warning about an argument which is not valid UTF-8 no longer appears in that case. Its text is English only, like the other messages shown before the translations are loaded.

## Not run
Windows (`GetFullPathNameW()` path, message box) and macOS (message box): no such machine is available.
