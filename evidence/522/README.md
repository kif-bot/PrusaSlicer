# #522 Dialogs: show that a dialog can be moved

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `geom.py`.

- Mouse over the empty header part of Print settings: before, no change; after, a hover background (and a move cursor, which Xvfb screenshots do not capture; covered by the `DialogTests` case "header drag area shows a move cursor").
- Resize grip: before, a faint 10 px grip of dots; after, 14 fpx and more opaque.
- Header corners: after, the top right corner is rounded like the window (it was square).

| | before | after |
|---|---|---|
| header hover | ![](before/522-header-hover-zoom.png) | ![](after/522-header-hover-zoom.png) |
| resize grip | ![](before/522-grip-zoom.png) | ![](after/522-grip-zoom.png) |

## Review round 1 of #553: zoomed crops

The earlier zoomed crops were blank (the crop tool in the build environment wrote empty images). The four header and grip images, full and zoomed, are from a new run of `r2.py` (`ONLY=522`) on master 8e7238a5ff ("before") and on the top of the E73 stack ("after", so the header shows the #541 title). `zoom.py` cuts the crops from the full screenshots.
