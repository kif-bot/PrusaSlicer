# #541 Single-tab dialogs: the tab as the title

This is a scripted GUI run under Xvfb (1600x1000, software GL). The same script ran on the base `epic/520-dialog-polish` 52d1764c31 ("before") and on the branch of this PR ("after"). Geometry [x, y, w, h] is in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `r1.py` (`ONLY=541`).

| dialog | before | after |
|---|---|---|
| Print settings [504, 184, 700, 700] | selected tab "Print" [504, 184, 47, 40], with the drag area right of it | title "Print" [514, 197, 29, 15], semi-bold, not clickable; drag area [553, 194, 581, 20] |
| Effective values [565, 380, 380, 200] | selected tab "Perimeters" [565, 380, 86, 40] | title "Perimeters", drag area [651, 390, 244, 20] |

| | before | after |
|---|---|---|
| Print settings | ![](before/541-print-settings-zoom.png) | ![](after/541-print-settings-zoom.png) |
| Effective values | ![](before/541-effective-values-zoom.png) | ![](after/541-effective-values-zoom.png) |

Dialogs with two or more tabs (for example Material selection: "Profiles", "Materials") are unchanged.
