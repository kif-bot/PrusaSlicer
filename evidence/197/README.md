# #197: the object extruder is ignored for a single-part object with a leftover part extruder

GUI session of 3.0 (master 330ddd5f00) on "Prusa CORE One INDX 8T 0.4 HF", 8 x Prusament PLA, print preset 0.20mm, 20 mm cubes.

- `197-gui-10`, `197-gui-11`: a plain single-part cube set to extruder 6 in the sidebar. The preview legend shows "Extruder 6" and the G-code prints it with T5 only. This works.
- `197-gui-40` to `197-gui-43`: two STL files loaded as one multi-part object (the parts get extruders 1 and 2), the second part deleted, then the remaining object set to extruder 6.
  - `41`: the sidebar shows 6, the object list badge shows 1.
  - `42`: deselected, the object is still drawn in the colour of extruder 1.
  - `43`: the preview legend shows only extruders 1 and 4. The G-code prints the object with T0.

The saved project has `object_settings.extruder = 6` and `volume_settings.extruder = 1` on the only volume.
