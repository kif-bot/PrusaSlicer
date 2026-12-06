# #521: Esc does not close dialogs; it should act on the innermost layer first

Part of epic #520 (E73). Fixed by "Dialogs: Esc acts on the innermost layer only".

## Environment
- **before:** `master` at 8e7238a5ff (3.0.0-alpha15), Linux x86_64, Release build. The files touched by the fix are identical on the PR base 55ce9bfae7.
- **after:** branch `epic/520-dialog-esc`, same build configuration.
- **Desktop application:** runs under Xvfb (1600x1000) and is driven through its test server (`--test`), with a throwaway profile and a generated 20 mm cube.

## Reproducer
`reproducer/esc.py` (with the helpers `drv.py`, `common.py`, `run.sh`), run from the root of a build tree with `reproducer/` copied to `evidence-73/`: `evidence-73/run.sh esc.py <out-dir>`. Each step presses Esc once and records which dialogs are open, whether the object is selected and whether the Height range tool is active. `esc.mp4` / `esc.gif` record the whole run.

## Result

| Step (one Esc press each) | before | after |
|---|---|---|
| A1: object selected, "More settings" open | dialog gone because the object was **deselected** | dialog closed, object stays selected |
| A2 | nothing | object deselected |
| B1: Height range tool with Layer range settings open | dialog gone because the **tool was left** | dialog closed, tool stays active |
| B2 | object deselected | tool left |
| B3 | nothing | object deselected |
| C1: Material selection + Material settings (child) open, parent clicked last | both stay open | child (Material settings) closed |
| C2 | both stay open | Material selection closed |
| D1: Print settings, text field being edited | edit cancelled, dialog stays | edit cancelled, dialog stays |
| D2 | dialog stays open | Print settings closed |
| E1: Preferences (modal) with an open combo list | combo list closed, dialog stays | combo list closed, dialog stays |
| E2 | Preferences stays open | Preferences closed |

Screenshots per step: `before/esc-<step>.png`, `after/esc-<step>.png`.

![before](before/esc.gif)
![after](after/esc.gif)

## Unit tests (`slic3r-shared-tests`, `DialogTests.cpp`, `DialogNavigationTests.cpp`)
The new tests use the new `RootItem::handle_escape()` and `Dialog::parent_dialog()`, so they do not build on the base commit; the GUI run above is the before/after reproducer. On the head all 26 dialog test cases pass:
- Esc closes the open dialog and the press is hidden from ImGui; with no dialog Esc is not consumed;
- a non-closable dialog is never closed (a non-closable modal still consumes Esc);
- the most recently focused dialog closes first;
- an open child dialog closes before its focused parent;
- a modal dialog closes before non-modal dialogs;
- an open combo list closes before its dialog, also inside a modal dialog;
- `DialogNavigation` tells a child dialog its parent.
