# #528 Pinned position kept after a temporary shrink

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `polish.py`, first part: Print settings moved down and pinned, main window 1600x960 → 1100x640 → 1600x960.

| step | before | after |
|---|---|---|
| placed and pinned | [304, 260, 700, 700] | [304, 260, 700, 700] |
| window 1100x640 | [304, 0, 700, 640] (clamped) | [304, 0, 700, 640] (clamped) |
| window 1600x960 again | [304, 0, 700, 700]: stays at the top | [304, 260, 700, 700]: back where it was |

| before | after |
|---|---|
| ![](before/528-3-large-again.png) | ![](after/528-3-large-again.png) |
