# #197: the object extruder is ignored for a single-part object with a leftover part extruder

GUI session of 3.0 (master 330ddd5f00) on "Prusa CORE One INDX 8T 0.4 HF", 8 x Prusament PLA, print preset 0.20mm, 20 mm cubes.

- `197-gui-10`, `197-gui-11`: a plain single-part cube set to extruder 6 in the sidebar. The preview legend shows "Extruder 6" and the G-code prints it with T5 only. This works.
- `197-gui-40` to `197-gui-43`: two STL files loaded as one multi-part object (the parts get extruders 1 and 2), the second part deleted, then the remaining object set to extruder 6.
  - `41`: the sidebar shows 6, the object list badge shows 1.
  - `42`: deselected, the object is still drawn in the colour of extruder 1.
  - `43`: the preview legend shows only extruders 1 and 4. The G-code prints the object with T0.

The saved project has `object_settings.extruder = 6` and `volume_settings.extruder = 1` on the only volume.

## Fix: before (`base/`) and after (`head/`)

Base: fork master `49a1e5714a`. Head: branch `epic/21-leftover-part-extruder` (two commits, PR linked from #197). Same steps on both, headless GUI: first-run wizard, *Offline*, **Prusa CORE One INDX 8T 0.4 HF**, 8 x Prusament PLA, print preset 0.20mm. Two 20 x 20 x 10 mm boxes (`partA.stl` at Z 0..10, `partB.stl` at Z 10..20) loaded together and answered *Yes* to "Multi-part object detected". Then `partB.stl` deleted (right-click, *Delete*), the remaining object set to extruder 6 in the sidebar, sliced and exported.

| Step | base | head |
|---|---|---|
| `1-loaded-two-files` | parts on extruders 1 and 2 | same |
| `2-after-deleting-part` | sidebar "Inherit from settings", list badge 1 | sidebar 1, badge 1 (the part extruder moved to the object) |
| `3-sidebar6-badge*` | sidebar 6, **badge still 1** | sidebar 6, badge 6 |
| `4-preview-tool` | legend "Extruder 1" only | legend "Extruder 6" only |
| `gcode-tools.txt` | **T0 only** (2 `T0` lines), 720.5 mm on T0 | **T5 only** (3 `T5` lines incl. the indented one of the INDX tool-change macro), 720.5 mm on T5 |

In `3-sidebar6-badge*` the object is selected, so it is drawn in the selection colour in both images; they show only the sidebar and the badge. The extruder colour is visible only with the object deselected: `197-gui-42` (the reported bug, drawn in the colour of extruder 1) and `head/7` (head, drawn in the colour of extruder 1, the extruder it prints with).

Head only, an object with its own extruder before the part delete (parity with 2.9.7: the remaining part's extruder moves to the object and replaces its value, so the part keeps printing with the extruder it printed with):
- `5-object-own-extruder4-before-delete`: a two-file object set to extruder 4 while it still has two parts (the parts keep 1 and 2, they print with 1 and 2).
- `6-after-delete-part-extruder1`: its second part deleted. The sidebar and the list badge show 1, the extruder of the remaining part.
- `7-after-delete-deselected`, `8-preview-tool`: drawn in the colour of extruder 1, preview legend "Extruder 1".
- `gcode-tools-own-extruder.txt`: **T0 only**, 720.5 mm on T0, the same tool the part printed with before the deletion.

The G-code was counted for every `T<n>` line including indented ones, and for the filament of moves with XY and positive E (G1/G2/G3) per tool.

Commit B, a loaded project that already has the leftover state (head only):
- The project: a single 20 mm cube with object extruder 6 and part extruder 1, the state an old project or base 3.0 leaves behind. It was saved from the head GUI with object extruder 6, then the part override `extruder` = 1 was added to its JSON. The 3MF is not published because it contains a local source path.
- Before: base shows this state as `base/3-sidebar6-badge1`, with sidebar 6 and list badge 1, while the G-code prints with T0 (`base/gcode-tools.txt`). The base was not rebuilt for this project; the existing base screenshot shows the same data state.
- `9-loaded-project-sidebar1-badge1`: head, the project opened. The sidebar shows 1, the extruder that prints, and so does the badge.
- `10-loaded-project-deselected`: drawn in the colour of extruder 1.
- `11-picked6-sidebar6-badge6`: extruder 6 picked in the sidebar. The sidebar and the badge show 6.
- `12-picked6-deselected`, `13-picked6-preview-tool`: drawn in the colour of extruder 6, preview legend "Extruder 6".
- `gcode-tools-loaded-project.txt`: as loaded **T0 only**, after the pick **T5 only**, 1245.2 mm each. Saved again after the pick, the project has object extruder 6 and no extruder on the volume.
