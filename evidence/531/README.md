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

## Review round 1: a pinned Material settings

Script: `r2.py` (`ONLY=531`), the same base ("before") and the head of the PR after round 1 ("after"). Recording of the whole sequence: [before](before/531-material-pinned.mp4), [after](after/531-material-pinned.mp4).

Steps:
1. Open Material settings, move it left and pin it.
2. Open Print settings from the sidebar and pin it too; it is in front of Material settings.
3. Click the material gear in the sidebar ("Show material settings"), then press Esc.
4. Open Material settings again from Material selection and click its close button.
5. Press Esc until nothing is open.

| step | before | after |
|---|---|---|
| 1. Material settings pinned | Material selection, Material settings | Material selection, Material settings |
| 2. Print settings opened and pinned | Print settings (the Material dialogs closed) | Material selection, Material settings, Print settings |
| 3. material gear | Material selection, Material settings (Print settings closed) | the same three; Material settings comes to the front |
| Esc | Material selection | Material selection, Print settings: Esc closed the pinned Material settings, not Print settings |
| 4. reopened, close button of Material settings | Material selection | Material selection, Print settings |
| 5. Esc | none | Print settings, then none |

| | before | after |
|---|---|---|
| recording | ![](before/531-material-pinned.gif) | ![](after/531-material-pinned.gif) |
| 2. Print settings opened | ![](before/531-7-print-settings-opened.png) | ![](after/531-7-print-settings-opened.png) |
| 3. material gear | ![](before/531-8-material-gear.png) | ![](after/531-8-material-gear.png) |
| Esc | ![](before/531-9-esc.png) | ![](after/531-9-esc.png) |
| 4. close button | ![](before/531-10-close-button.png) | ![](after/531-10-close-button.png) |
