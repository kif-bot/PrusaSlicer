# E04 review round 1 (PR #471)

Before: 66ee81e4e8 (head reviewed in round 1). After: 1fef34a6fb. Linux, Release build, Ubuntu 26.04 container.

## Unit tests on the reviewed head
`before/review-r1-tests.cpp` is the `FileOpeningInteractorTests.cpp` of 66ee81e4e8 with `[R1]` cases added. They use only the API of that head, plus copies of its sender (`get_init_params_in_string()`) and its `compose_message_json()`. The receiver is the real `AbstractAppInstanceMessageHandler`. Result: `before/review-r1-tests.log`, 5 of 5 cases fail (14 of 20 assertions):

| Finding | Case | On 66ee81e4e8 |
|---|---|---|
| 1 | unsaved preset changes | the tab with the changes is removed |
| 1 | changed during the load | the tab with the changes is removed |
| 1 | another tab selected during the load | the newly selected tab is removed, the original stays |
| 1 | original closed during the load | the newly selected tab is removed |
| 6 | `project.3mf` + directory `parts.stl` | the directory counts as a model, the 3MF is imported as geometry |
| 4 | sender in B asks for `project.3mf` that exists only in the receiver's A | A's file is opened |
| 4 | `--printer-profile draft.3mf project.3mf` | `draft.3mf` is forwarded as a file |
| 5 | both in `prints;2026`, forwarding `part.stl` | nothing arrives: the path is split at the semicolon |

The same scenarios are in the new tests on the head, which pass: `after/tests-FileOpen.log` (40 cases), `after/tests-OpenRequestQueue.log` (3), `after/tests-AppInstance.log` (5). Full `ctest`: `after/ctest.log`, 15/15 passed.

## Second instance, GUI (Linux, D-Bus)
`reproducer/run-forward.sh OUT CASE` starts the app headless with the in-app test server, then a second instance with `--single-instance` in the same D-Bus session. `tree.json` is the widget tree of the first instance at the end, `canvas.png` its window. Summaries: `before/gui-forward.txt`, `after/gui-forward.txt`.

| Case | Before (66ee81e4e8) | After |
|---|---|---|
| `other-dir`: first instance in `dir-a` (has `project.3mf`), second in `dir-b` asks for `project.3mf` | opens `dir-a/project.3mf` (`receiver.stl`) | nothing opened, "This file can't be opened, it does not exist: project.3mf" |
| `semicolon`: both in `prints;2026`, second forwards `part.stl` | nothing opened | `part.stl` imported |
| `option-value`: second gets `--printer-profile draft.3mf project.3mf` | `draft.stl` and `boxed.stl` imported as geometry into "New project" | `project.3mf` opens as the project (`boxed.stl`); `draft.3mf` is not opened |
| `startup`: `first.3mf` on the command line, `second.3mf` forwarded while the first instance starts | two projects | two projects |

The `startup` case gives two projects on both heads: in this setup the merge of finding 2 does not reproduce on Linux, although the second instance sent its message before the first one reported ready. The merge needs a request queued before `finish_init()`, as a macOS open-documents event during startup is. It is covered by the `[OpenRequestQueue]` tests and by "open_external opens separate batches each on its own". The second instance exits with code 1 after forwarding on both heads; that is unchanged.

## Command line, rerun on the head
`after/gui-84/` reruns the GUI part of `evidence/84/reproducer/run-all.sh` on the head: `cube.stl` is loaded into "New project"; `project.3mf` opens as the only tab (the disposable start tab is replaced); `CUBE.STL print.gcode` loads the model and reports `print.gcode` as unsupported.

## Not run
Finding 3 (Windows `WM_COPYDATA` registration) and the macOS `OSXStoreOpenFiles()` override: no Windows or macOS machine is available. The shared queue and the message payload are covered by the unit tests above.
