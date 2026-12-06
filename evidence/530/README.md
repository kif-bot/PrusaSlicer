# #530 Reset size and position, pin tooltip

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `polish.py`, after the #528 part (Print settings moved and pinned).

| step | before | after |
|---|---|---|
| pin tooltip, pinned | "Unpin" | "Forget position and size" |
| right click on the empty header part | nothing | menu "Reset size and position" |
| reset | not available | [504, 184, 700, 700]: default place and size, unpinned |
| pin tooltip, unpinned | "Pin" | "Remember position and size" |

| header menu | after reset |
|---|---|
| ![](after/530-2-header-menu.png) | ![](after/530-3-reset.png) |

Title styling for single-tab dialogs: done in #541.

## Review round 1: menu position in a moved dialog

Run: `r1.py` (`ONLY=530`). Correction: both captures are from builds that already contain the menu position fix. The "before" build was `epic/520-dialog-polish` 52d1764c31, which is the round 1 fix itself, not the original #530 commit. The "after" build was the top of the E73 stack (56c4cfab1e). Print settings is moved to [764, 260], and the header is right-clicked at [1379, 280].

| | 52d1764c31 | 56c4cfab1e |
|---|---|---|
| menu item "Reset size and position" | [1351, 287, 133, 16] | [1351, 287, 133, 16] |

Both captures show the fixed behavior: the menu opens at the pointer, inside the viewport. No desktop capture of the code before the fix exists. Only the unit test shows the difference: with the old `ContextPopup`, "Dialog: header menu opens at the pointer inside the viewport" finds the menu at x = 2086 for a pointer at x = 1111.

| 52d1764c31 | 56c4cfab1e |
|---|---|
| ![](before/530-menu-at-pointer.png) | ![](after/530-menu-at-pointer.png) |
