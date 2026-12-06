# #527 Font-scaled settings dialog sizes

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `polish.py`, last part: application font size set to the maximum, 18 pt, then Print settings opened.

| | before | after |
|---|---|---|
| Print settings at 18 pt | [304, 260, 700, 700] (the pinned geometry of the earlier step; 700 px wide at any font size) | [46, 0, 1145, 960]: 700 fpx = 1145 px at 18 pt, height clamped to the canvas |
| screenshot | ![](before/527-print-settings-18pt.png) | ![](after/527-print-settings-18pt.png) |

At the default 11 pt nothing changes (1 fpx = 1 px).

## Review round 2: 200 %, the same starting geometry

Script: `p527.py`. A fresh application home in each build, so Print settings is not pinned and opens at its default place and size. The main window is 1600x960 (canvas 1509x960). The application font size is set to 22 pt in the settings file: 200 % of the 11 pt default, beyond the 18 pt maximum of the Preferences field. Builds: the PR base `epic/520-dialog-maximize` 73a0737c89 ("before") and the code of the PR head ("after", `epic/520-dialog-polish`; the build is 52d1764c31, which has the same source code as the head 0682253003 except for the tests).

| | before | after |
|---|---|---|
| Print settings at 11 pt | [504, 184, 700, 700] | [504, 184, 700, 700] |
| Print settings at 22 pt (200 %) | [484, 260, 700, 700]: 700 px at any font size | [0, 0, 1400, 960]: 700 fpx = 1400 px, the height clamped to the canvas |

| | before | after |
|---|---|---|
| 22 pt | ![](r2-before/527-print-settings-22pt.png) | ![](r2-after/527-print-settings-22pt.png) |
| 11 pt | ![](r2-before/527-print-settings-11pt.png) | ![](r2-after/527-print-settings-11pt.png) |
