# #529 Color mix minimum size

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `polish.py`, Color mix part: the 5-slot MMU3 test project `src/slic3r-shared/test/data/wipe_tower.3mf` (enables Color mix), main window 1100x640 (canvas 1050x640), then the resize grip dragged by (-300, -300).

| step | before | after |
|---|---|---|
| open | [0, 0, 980, 640] (minimum 980x660 fpx, more than the canvas) | [0, 0, 980, 640] |
| shrink with the grip | [0, 0, 980, 640]: cannot get smaller | [0, 0, 800, 480]: new minimum, the panes scroll |

| before, after the shrink attempt | after, shrunk |
|---|---|
| ![](before/529-color-mix-shrunk.png) | ![](after/529-color-mix-shrunk.png) |
