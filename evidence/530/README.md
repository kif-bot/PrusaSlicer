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

Title styling for single-tab dialogs: proposed in #541 (needs-human).
