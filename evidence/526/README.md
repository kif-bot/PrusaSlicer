# #526 Maximize into the work area

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `max.py`. Print settings is opened from the sidebar, then maximized. The "after" run is from the top of the E73 stack (56c4cfab1e), so the headers show the #541 title.

| step | before | after |
|---|---|---|
| maximized | [0, 0, 1509, 981]: whole canvas, over the top bar and both panels | [315, 45, 899, 926]: below the top bar, between the object list and the sidebar, 10 fpx margin |
| object list collapsed | [0, 0, 1509, 981] | [10, 98, 1204, 873]: whole width left of the sidebar, below the collapsed list |
| object list expanded again | [0, 0, 1509, 981] | [315, 45, 899, 926] |
| main window 1300x800 | [0, 0, 1250, 800] | [315, 45, 640, 745]: the work area wins over the 700 px minimum width |
| restored | [504, 195, 700, 700] | [504, 195, 700, 700] |

| before | after | after, object list collapsed |
|---|---|---|
| ![](before/max-1-maximized.png) | ![](after/max-1-maximized.png) | ![](after/max-2-object-list-collapsed.png) |

Recordings: [before/max.gif](before/max.gif) ([mp4](before/max.mp4)), [after/max.gif](after/max.gif) ([mp4](after/max.mp4)).

## Review round 1: small windows, Color mix, Preview legend

Run: `r1.py` at the top of the E73 stack (56c4cfab1e).

| case | after |
|---|---|
| main window 1280x800, both panels: Print settings maximized | [315, 45, 620, 745]: between the object list and the sidebar (canvas 1230 px) |
| Color mix (5-slot project, 980x660 minimum) maximized in a 1280x800 window | [315, 45, 620, 745]; the same rectangle in six reads over 2 s |
| Preview with the Legend expanded and Objects collapsed: Preferences maximized | [315, 45, 899, 905]; the Legend [5, 93, 300, 204] stays clear |

| Print settings, 1280x800 | Color mix, 1280x800 | Preview with the Legend |
|---|---|---|
| ![](after/526-1-print-settings-small-window.png) | ![](after/526-2-color-mix-maximized.png) | ![](after/526-3-preview-legend.png) |

## Review round 2: the PR base and the PR head

The same `max.py` run, now on exact revisions of this PR: the PR base `epic/520-dialog-geometry` 0eafa8cc3b ("before") and the PR head `epic/520-dialog-maximize` 73a0737c89 ("after").

| step | before | after |
|---|---|---|
| maximized | [0, 0, 1509, 981] | [315, 45, 899, 926] |
| object list collapsed | [0, 0, 1509, 981] | [10, 98, 1204, 873] |
| object list expanded again | [0, 0, 1509, 981] | [315, 45, 899, 926] |
| main window 1300x800 | [0, 0, 1250, 800] | [315, 45, 640, 745] |
| main window 1600x960 again | [0, 0, 1509, 960] | [315, 45, 899, 905] |
| restored | [504, 195, 700, 700] | [504, 195, 700, 700] |

| | before | after |
|---|---|---|
| maximized | ![](r2-before/max-1-maximized.png) | ![](r2-after/max-1-maximized.png) |
| object list collapsed | ![](r2-before/max-2-object-list-collapsed.png) | ![](r2-after/max-2-object-list-collapsed.png) |
| main window 1300x800 | ![](r2-before/max-4-smaller-window.png) | ![](r2-after/max-4-smaller-window.png) |
| recording | ![](r2-before/max.gif) ([mp4](r2-before/max.mp4)) | ![](r2-after/max.gif) ([mp4](r2-after/max.mp4)) |
