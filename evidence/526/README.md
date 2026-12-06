# #526 Maximize into the work area

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `max.py`. Print settings opened from the sidebar, then maximized.

| step | before | after |
|---|---|---|
| maximized | [0, 0, 1509, 981]: whole canvas, over the top bar and both panels | [315, 45, 899, 926]: below the top bar, between the object list and the sidebar, 10 fpx margin |
| object list collapsed | [0, 0, 1509, 981] | [10, 98, 1204, 873]: whole width left of the sidebar, below the collapsed list |
| object list expanded again | [0, 0, 1509, 981] | [315, 45, 899, 926] |
| main window 1300x800 | [0, 0, 1250, 800] | [315, 45, 700, 745] (Print settings keeps its 700 px minimum width) |
| restored | [504, 195, 700, 700] | [504, 195, 700, 700] |

| before | after | after, object list collapsed |
|---|---|---|
| ![](before/max-1-maximized.png) | ![](after/max-1-maximized.png) | ![](after/max-2-object-list-collapsed.png) |

Recordings: [before/max.gif](before/max.gif) ([mp4](before/max.mp4)), [after/max.gif](after/max.gif) ([mp4](after/max.mp4)).
