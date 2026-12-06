# #522 Dialogs: show that a dialog can be moved

Scripted GUI run under Xvfb (1600x1000, software GL), the same script on master 8e7238a5ff ("before") and on the E73 dialog stack ("after"). Geometry [x, y, w, h] in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `geom.py`.

- Mouse over the empty header part of Print settings: before, no change; after, a hover background (and a move cursor, which Xvfb screenshots do not capture; covered by the `DialogTests` case "header drag area shows a move cursor").
- Resize grip: before, a faint 10 px triangle; after, 14 fpx and more opaque.
- Header corners: after, the top right corner is rounded like the window (it was square).

| | before | after |
|---|---|---|
| header hover | ![](before/522-header-hover-zoom.png) | ![](after/522-header-hover-zoom.png) |
| resize grip | ![](before/522-grip-zoom.png) | ![](after/522-grip-zoom.png) |
