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

Run: `r1.py` (`ONLY=530`). The before build is the original #530 commit (`epic/520-dialog-polish` 52d1764c31). The after build is the top of the E73 stack (56c4cfab1e). Print settings is moved to [764, 260], and the header is right-clicked at [1379, 280].

| | before | after |
|---|---|---|
| menu item "Reset size and position" | [1351, 287, 133, 16] | [1351, 287, 133, 16] |

The desktop run shows the menu at the pointer in both builds. The wrong layout position from the review shows in the unit test: with the old `ContextPopup`, "Dialog: header menu opens at the pointer inside the viewport" finds the menu at x = 2086 for a pointer at x = 1111. Now the menu opens at the pointer, inside the viewport.

| before | after |
|---|---|
| ![](before/530-menu-at-pointer.png) | ![](after/530-menu-at-pointer.png) |
