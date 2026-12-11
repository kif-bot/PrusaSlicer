| slice | transition kind | n | XY travel to next object's first point in block | between_objects_gcode | worst whole-object cancel | worst mid-object cancel |
|---|---|---|---|---|---|---|
| seq_coreone_profile | next_sequential_object | 2 | {'next': 2} | - | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_firmware_noramp_nowipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_firmware_noramp_wipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_firmware_ramp_nowipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_firmware_ramp_wipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_mk4_profile | next_sequential_object | 2 | {'next': 2} | - | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_octoprint_noramp_nowipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | nostop: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 1<br>stoptags: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_octoprint_noramp_wipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | nostop: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 1<br>stoptags: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_octoprint_ramp_nowipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | nostop: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 1<br>stoptags: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seq_octoprint_ramp_wipe | next_sequential_object | 2 | {'next': 2} | {'none': 2} | nostop: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 1<br>stoptags: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seqavoid_firmware_noramp | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seqavoid_firmware_ramp | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seqbrim_firmware | next_sequential_object | 2 | {'next': 2} | {'none': 2} | stoptags: obj 0 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 0 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| seqbrim_octoprint | next_sequential_object | 2 | {'next': 2} | {'none': 2} | nostop: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj seq_a.stl 0/1 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 1<br>stoptags: obj seq_a.stl 1/1 bad, xy 0.0 mm, e 0.7; low travels 0 |
| sim_coreone_profile | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 40.208 mm, e 0.0; low travels 0 | stoptags: obj 0 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| sim_firmware_noramp_nowipe | same_layer | 50 | {'next': 50} | - | stoptags: obj 2 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 2 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| sim_firmware_noramp_wipe | same_layer | 50 | {'next': 50} | - | stoptags: obj 2 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 2 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| sim_firmware_ramp_nowipe | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 39.985 mm, e 0.0; low travels 0 | stoptags: obj 0 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| sim_firmware_ramp_wipe | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 40.129 mm, e 0.0; low travels 0 | stoptags: obj 0 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| sim_mk4_profile | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 39.829 mm, e 0.0; low travels 0 | stoptags: obj 0 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| sim_octoprint_noramp_nowipe | same_layer | 50 | {'next': 50} | - | nostop: obj cube_c.stl 0/25 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj cube_c.stl 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj cube_c.stl 11/11 bad, xy 0.0 mm, e 0.7; low travels 0<br>stoptags: obj cube_c.stl 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| sim_octoprint_noramp_wipe | same_layer | 50 | {'next': 50} | - | nostop: obj cube_c.stl 0/25 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj cube_c.stl 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj cube_c.stl 11/11 bad, xy 0.0 mm, e 0.7; low travels 0<br>stoptags: obj cube_c.stl 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| sim_octoprint_ramp_nowipe | same_layer | 50 | {'next': 50} | - | nostop: obj cube_a.stl 24/24 bad, xy 39.985 mm, e 0.0; low travels 0<br>stoptags: obj cube_a.stl 24/24 bad, xy 39.985 mm, e 0.0; low travels 0 | nostop: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0<br>stoptags: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| sim_octoprint_ramp_wipe | same_layer | 50 | {'next': 50} | - | nostop: obj cube_a.stl 24/24 bad, xy 40.129 mm, e 0.0; low travels 0<br>stoptags: obj cube_a.stl 24/24 bad, xy 40.129 mm, e 0.0; low travels 0 | nostop: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0<br>stoptags: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| simavoid_firmware_noramp | same_layer | 50 | {'next': 50} | - | stoptags: obj 2 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 2 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| simavoid_firmware_ramp | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 39.985 mm, e 0.0; low travels 1 | stoptags: obj 0 10/10 bad, xy 45.335 mm, e 0.7; low travels 1 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| simavoid_octoprint_noramp | same_layer | 50 | {'next': 50} | - | nostop: obj cube_c.stl 0/25 bad, xy 0.0 mm, e 0.0; low travels 0<br>stoptags: obj cube_c.stl 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | nostop: obj cube_c.stl 11/11 bad, xy 0.0 mm, e 0.7; low travels 0<br>stoptags: obj cube_c.stl 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| simavoid_octoprint_ramp | same_layer | 50 | {'next': 50} | - | nostop: obj cube_a.stl 24/24 bad, xy 39.985 mm, e 0.0; low travels 0<br>stoptags: obj cube_a.stl 24/24 bad, xy 39.985 mm, e 0.0; low travels 1 | nostop: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0<br>stoptags: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 1 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| simbrim_firmware | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 40.208 mm, e 0.0; low travels 0 | stoptags: obj 0 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| simbrim_octoprint | same_layer | 50 | {'next': 50} | - | nostop: obj cube_a.stl 24/24 bad, xy 40.208 mm, e 0.0; low travels 0<br>stoptags: obj cube_a.stl 24/24 bad, xy 40.208 mm, e 0.0; low travels 0 | nostop: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0<br>stoptags: obj cube_a.stl 10/10 bad, xy 45.335 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |
| simlayergcode_firmware_noramp | same_layer | 50 | {'next': 50} | - | stoptags: obj 2 0/25 bad, xy 0.0 mm, e 0.0; low travels 0 | stoptags: obj 2 11/11 bad, xy 0.0 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'next': 24} | - |  |  |
| simlayergcode_firmware_ramp | same_layer | 50 | {'next': 50} | - | stoptags: obj 0 24/24 bad, xy 137.657 mm, e 0.0; low travels 0 | stoptags: obj 0 10/10 bad, xy 137.657 mm, e 0.7; low travels 0 |
|  | layer_change | 24 | {'prev': 24} | - |  |  |

### seq_coreone_profile
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex5 travel_xy@none travel_z@none temperature@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seq_firmware_noramp_nowipe
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex3 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xy@next travel_z@next deretract@next`

### seq_firmware_noramp_wipe
- next_sequential_object (2):
  - 2x `retract@prev wipe@prev stop_label@none travel_z@nonex3 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xy@next travel_z@next deretract@next`

### seq_firmware_ramp_nowipe
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex6 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seq_firmware_ramp_wipe
- next_sequential_object (2):
  - 2x `retract@prev wipe@prev stop_label@none travel_z@nonex2 travel_xyz@nonex6 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seq_mk4_profile
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex4 travel_xy@none travel_z@none temperature@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seq_octoprint_noramp_nowipe
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex3 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xy@next travel_z@next deretract@next`

### seq_octoprint_noramp_wipe
- next_sequential_object (2):
  - 2x `retract@prev wipe@prev stop_label@none travel_z@nonex3 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xy@next travel_z@next deretract@next`

### seq_octoprint_ramp_nowipe
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex6 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seq_octoprint_ramp_wipe
- next_sequential_object (2):
  - 2x `retract@prev wipe@prev stop_label@none travel_z@nonex2 travel_xyz@nonex6 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seqavoid_firmware_noramp
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex3 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xy@next travel_z@next deretract@next`

### seqavoid_firmware_ramp
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex6 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`

### seqbrim_firmware
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex5 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`
- skirt/brim print order: object None (4 lines); brim of 0 in block None (92 lines); brim of 1 in block None (91 lines); brim of 2 in block None (91 lines); object 0 (983 lines); object 1 (984 lines); object 2 (984 lines)

### seqbrim_octoprint
- next_sequential_object (2):
  - 2x `retract@prev stop_label@none travel_z@nonex2 travel_xyz@nonex5 travel_xy@none travel_z@none temperature@none between_objects_gcode@none travel_z@none start_label@next travel_xyz@next travel_z@next deretract@next`
- skirt/brim print order: object None (4 lines); brim of seq_a.stl in block None (92 lines); brim of seq_b.stl in block None (91 lines); brim of seq_c.stl in block None (91 lines); object seq_a.stl (983 lines); object seq_b.stl (984 lines); object seq_c.stl (984 lines)

### sim_coreone_profile
- same_layer (50):
  - 24x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 19x `retract@prev travel_xyz@prevx2 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 4x `retract@prev travel_xyz@prevx3 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx5 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`

### sim_firmware_noramp_nowipe
- same_layer (50):
  - 50x `retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### sim_firmware_noramp_wipe
- same_layer (50):
  - 40x `retract@prev wipe@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 10x `retract@prev wipe@prev retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 19x `retract@prev wipe@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 5x `retract@prev wipe@prev retract@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### sim_firmware_ramp_nowipe
- same_layer (50):
  - 27x `retract@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 23x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`

### sim_firmware_ramp_wipe
- same_layer (50):
  - 20x `retract@prev wipe@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 20x `retract@prev wipe@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 7x `retract@prev wipe@prev retract@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 19x `retract@prev wipe@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`
  - 5x `retract@prev wipe@prev retract@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`

### sim_mk4_profile
- same_layer (50):
  - 25x `retract@prev travel_xyz@prevx3 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 23x `retract@prev travel_xyz@prevx2 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 2x `retract@prev travel_xyz@prevx4 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 21x `retract@prev travel_z@prev travel_xyz@prevx4 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`
  - 2x `retract@prev travel_z@prev travel_xyz@prevx4 stop_label@none start_label@next travel_z@next deretract@next`
  - 1x `retract@prev travel_z@prev travel_xyz@prevx4 travel_xy@prev temperature@prev stop_label@none start_label@next travel_z@next deretract@next`

### sim_octoprint_noramp_nowipe
- same_layer (50):
  - 50x `retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### sim_octoprint_noramp_wipe
- same_layer (50):
  - 40x `retract@prev wipe@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 10x `retract@prev wipe@prev retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 19x `retract@prev wipe@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 5x `retract@prev wipe@prev retract@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### sim_octoprint_ramp_nowipe
- same_layer (50):
  - 27x `retract@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 23x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`

### sim_octoprint_ramp_wipe
- same_layer (50):
  - 20x `retract@prev wipe@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 20x `retract@prev wipe@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 7x `retract@prev wipe@prev retract@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 19x `retract@prev wipe@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`
  - 5x `retract@prev wipe@prev retract@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`

### simavoid_firmware_noramp
- same_layer (50):
  - 50x `retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### simavoid_firmware_ramp
- same_layer (50):
  - 27x `retract@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 23x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev travel_z@prev stop_label@none start_label@next deretract@next`

### simavoid_octoprint_noramp
- same_layer (50):
  - 50x `retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prevx2 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### simavoid_octoprint_ramp
- same_layer (50):
  - 27x `retract@prev travel_xyz@prevx6 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 23x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx6 travel_xy@prev travel_z@prev stop_label@none start_label@next deretract@next`

### simbrim_firmware
- same_layer (50):
  - 24x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 19x `retract@prev travel_xyz@prevx2 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 4x `retract@prev travel_xyz@prevx3 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx5 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`
- skirt/brim print order: object None (4 lines); brim of 0 in block None (92 lines); brim of 1 in block None (92 lines); brim of 2 in block None (89 lines); object 2 (52 lines); object 1 (52 lines); object 0 (52 lines); object 2 (98 lines); object 1 (98 lines); object 0 (99 lines); object 2 (86 lines); object 1 (86 lines)

### simbrim_octoprint
- same_layer (50):
  - 24x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 19x `retract@prev travel_xyz@prevx2 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 4x `retract@prev travel_xyz@prevx3 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `retract@prev travel_z@prev travel_xyz@prevx5 travel_xy@prev stop_label@none start_label@next travel_z@next deretract@next`
- skirt/brim print order: object None (4 lines); brim of cube_a.stl in block None (92 lines); brim of cube_b.stl in block None (92 lines); brim of cube_c.stl in block None (89 lines); object cube_c.stl (52 lines); object cube_b.stl (52 lines); object cube_a.stl (52 lines); object cube_c.stl (98 lines); object cube_b.stl (98 lines); object cube_a.stl (99 lines); object cube_c.stl (86 lines); object cube_b.stl (86 lines)

### simlayergcode_firmware_noramp
- same_layer (50):
  - 50x `retract@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `before_layer_gcode@prev retract@prev travel_z@prev layer_gcode_move@prev travel_z@prev stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`

### simlayergcode_firmware_ramp
- same_layer (50):
  - 24x `retract@prev travel_xyz@prevx5 stop_label@none start_label@next travel_xy@next travel_z@next deretract@next`
  - 19x `retract@prev travel_xyz@prevx2 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
  - 4x `retract@prev travel_xyz@prevx3 stop_label@none start_label@next travel_xyz@next travel_z@next deretract@next`
- layer_change (24):
  - 24x `before_layer_gcode@prev retract@prev travel_z@prev travel_xyz@prevx5 travel_xy@prev layer_gcode_move@prev stop_label@none start_label@next travel_z@next deretract@next`

