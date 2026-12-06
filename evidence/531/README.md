# #531 Pinned dialogs stay open

This is a scripted GUI run under Xvfb (1600x1000, software GL). The same script ran on the base `epic/520-dialog-polish` 52d1764c31 ("before") and on the branch of this PR ("after"). The open popups are read from the UI tree. Reproducer: [522/reproducer](../522/reproducer) (`run.sh <script> <out>` in the build environment). Script: `r1.py` (`ONLY=531`).

Steps:
1. Move Print settings to [0, 244] and pin it.
2. Open Material settings from the sidebar (Material selection with its child Material settings).
3. Press Esc three times.
4. Unpin Print settings and open Material settings again.

| step | before | after |
|---|---|---|
| Material settings opened next to the pinned Print settings | Material selection, Material settings; Print settings closed | Material selection, Material settings, Print settings |
| Esc | Material selection | Material selection, Print settings |
| Esc | none | Print settings |
| Esc | none | none |
| unpinned, Material settings opened | Material selection, Material settings | Material selection, Material settings (Print settings closed) |

| | before | after |
|---|---|---|
| Print settings pinned | ![](before/531-1-print-settings-pinned.png) | ![](after/531-1-print-settings-pinned.png) |
| Material settings opened | ![](before/531-2-material-settings-opened.png) | ![](after/531-2-material-settings-opened.png) |
| after one Esc | ![](before/531-3-after-esc.png) | ![](after/531-3-after-esc.png) |
| unpinned, Material settings opened | ![](before/531-5-unpinned.png) | ![](after/531-5-unpinned.png) |
