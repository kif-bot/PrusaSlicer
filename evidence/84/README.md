# #84: files given on the command line are not opened (E04)

Base: fork `master` 415eddc52e ("before"). After: branch `epic/4-desktop-open-files` at dcad103390. The last commit of the PR (66ee81e4e8, upper-case `.SVG` in the add-part menu) does not touch this path; the unit tests and the full `ctest` were rerun on it.

## Reproducer
`reproducer/run-all.sh LABEL` is run from the root of a Release build tree (Linux, headless).
For each case, `reproducer/run-gui.sh` creates the input files, starts
`slic3r-app-launcher --test PORT:PASSWORD FILE...` under Xvfb with a throwaway profile, waits until the
UI is ready plus 20 s for the loading jobs, then saves the UI tree (`GET /tree`) and a canvas
screenshot (`GET /screenshot`). `summarize_tree.py` lists the tree texts that name the files.

| case | command line | before | after |
|---|---|---|---|
| model | `cube.stl` | empty "New project", "Add objects to slice" | `cube.stl` in the object list |
| project | `project.3mf` (exported from `boxed.stl` by the CLI) | empty "New project" | project tab `project` with `boxed.stl`; the empty initial project is replaced, not kept as a second tab |
| mixed, upper case | `CUBE.STL print.gcode` | empty "New project" | `CUBE.STL` loaded; notification "This file can't be opened, its type is not supported: print.gcode" |

The first-start onboarding dialog of the fresh profile stays open in the screenshots. It covers
the middle of the 3D scene; the object list (left), the project tab (top), the sidebar (right) and
the notification show the result.

![model](gui-stl-before-after.png)
![project](gui-3mf-before-after.png)
![mixed](gui-mixed-before-after.png)

`before/` and `after/` hold the full screenshots, the tree excerpts (`gui-*.txt`) and the output of
`slic3r-shared-tests "[FileOpen]"`. After the fix it includes the new routing tests
(`split_openable_files`, `paths_from_command_line`, `FileOpeningInteractor::open_external`).
Those tests use a new API, so they do not compile on the base commit. The GUI runs above are the
failing reproducer on the base.

## Review round 1
Tests on the reviewed head 66ee81e4e8 and on 1fef34a6fb, and second-instance GUI runs before and after: [review-r1/](review-r1/README.md).
