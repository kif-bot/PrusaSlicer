# #523 Preferences: movable, resizable and pinnable, still modal

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Scripts: `geom.py` (geometry), `drag.py` (recording, also for #524 and #525).

| step | before | after |
|---|---|---|
| open | [405, 141, 700, 700], no drag area, no pin or maximize button | [405, 141, 700, 700], drag area, pin and maximize buttons |
| header drag by (-250, +60) | [405, 141, 700, 700] | [155, 201, 700, 700] |
| corner and left edge resize | [405, 141, 700, 700] | [75, 201, 800, 660] |
| maximize | not available | [315, 45, 899, 926] (work area, #526) |
| pinned, closed, reopened | not available | [255, 181, 740, 680] → [255, 181, 740, 680] |

The dialog stays modal: the rest of the UI is blocked while it is open.

| before | after |
|---|---|
| ![](before/drag.gif) | ![](after/drag.gif) |

Recordings: [before/drag.mp4](before/drag.mp4), [after/drag.mp4](after/drag.mp4).
