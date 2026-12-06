# #541 Single-tab dialogs: the tab as the title

This is a scripted GUI run under Xvfb (1600x1000, software GL). The same script ran on the base `epic/520-dialog-polish` 52d1764c31 ("before") and on the branch of this PR ("after"). Geometry [x, y, w, h] is in canvas pixels, read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `r2.py` (`ONLY=541`); the zoomed header crops are cut from the full screenshots by `zoom.py` from the rectangles in `crops.json`.

| dialog | before | after |
|---|---|---|
| Print settings [504, 184, 700, 700] | selected tab button "Print" [504, 184, 47, 40], bold, on the darker tab background; drag area [561, 194, 573, 20] | title "Print" [514, 197, 28, 15], semi-bold (Inter SemiBold, weight 600), not clickable, on the header background; drag area [552, 194, 582, 20] |
| Effective values [565, 380, 380, 200] | selected tab button "Perimeters" [565, 380, 86, 40], bold; drag area [661, 390, 234, 20] | title "Perimeters" [575, 393, 65, 15], semi-bold, not clickable; drag area [650, 390, 245, 20] |

| | before | after |
|---|---|---|
| Print settings | ![](before/541-print-settings-zoom.png) | ![](after/541-print-settings-zoom.png) |
| Effective values | ![](before/541-effective-values-zoom.png) | ![](after/541-effective-values-zoom.png) |

Full screenshots: [before](before/541-print-settings.png), [after](after/541-print-settings.png) (Print settings); [before](before/541-effective-values.png), [after](after/541-effective-values.png) (Effective values).

Dialogs with two or more tabs (for example Material selection: "Profiles", "Materials") are unchanged.

## Review round 1

- The title used the bold face (weight 700). It now uses a new semi-bold face, `Inter-SemiBold.ttf`, a static instance (weight 600) of the Inter variable font of the bundled Inter version.
- The earlier zoomed crops were blank (the crop tool in the build environment wrote empty images) and the Effective values "after" screenshot was a copy of the "before" one. All images of this directory are from a new run of both builds.
