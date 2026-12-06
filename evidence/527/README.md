# #527 Font-scaled settings dialog sizes

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `polish.py`, last part: application font size set to the maximum, 18 pt, then Print settings opened.

| | before | after |
|---|---|---|
| Print settings at 18 pt | [304, 260, 700, 700] (the pinned geometry of the earlier step; 700 px wide at any font size) | [46, 0, 1145, 960]: 700 fpx = 1145 px at 18 pt, height clamped to the canvas |
| screenshot | ![](before/527-print-settings-18pt.png) | ![](after/527-print-settings-18pt.png) |

At the default 11 pt nothing changes (1 fpx = 1 px).
