| case | result | layers | differing layers: moved travel / feedrate / M73 only | moved travels | in the next object's block | lines they moved behind | unexplained layers |
|---|---|---|---|---|---|---|---|
| 20mm_cube-vase-noramp | identical | 100 | | | | | |
| 20mm_cube-vase-ramp | explained | 100 | 99 / 0 / 0 | 99 | 99/99 | {'comment': 297} | 0 |
| A-noramp-octoprint | identical | 60 | | | | | |
| A-ramp-firmware | explained | 60 | 59 / 0 / 0 | 59 | 59/59 | {'comment': 177, 'label': 118} | 0 |
| A-ramp-nolabels | explained | 60 | 59 / 0 / 0 | 59 | no labels | {'comment': 177} | 0 |
| bridge-noramp-octoprint | identical | 40 | | | | | |
| bridge-ramp-firmware | explained | 40 | 39 / 0 / 0 | 39 | 39/39 | {'comment': 117, 'label': 78} | 0 |
| bridge-ramp-nolabels | explained | 40 | 39 / 0 / 0 | 39 | no labels | {'comment': 117} | 0 |
| cube_with_hole-noramp-octoprint | identical | 50 | | | | | |
| cube_with_hole-ramp-firmware | explained | 50 | 49 / 0 / 0 | 49 | 49/49 | {'comment': 147, 'label': 98} | 0 |
| cube_with_hole-ramp-nolabels | explained | 50 | 49 / 0 / 0 | 49 | no labels | {'comment': 147} | 0 |
| extruder_idler-noramp-octoprint | identical | 190 | | | | | |
| extruder_idler-ramp-firmware | **unexplained differences** | 190 | 182 / 0 / 0 | 182 | 182/182 | {'comment': 546, 'label': 364} | 7 |
| extruder_idler-ramp-nolabels | **unexplained differences** | 190 | 182 / 0 / 0 | 182 | no labels | {'comment': 546} | 7 |
| frog_legs-noramp-octoprint | identical | 10 | | | | | |
| frog_legs-ramp-firmware | explained | 10 | 9 / 0 / 0 | 9 | 9/9 | {'comment': 27, 'label': 18} | 0 |
| frog_legs-ramp-nolabels | explained | 10 | 9 / 0 / 0 | 9 | no labels | {'comment': 27} | 0 |
| ipadstand-noramp-octoprint | identical | 150 | | | | | |
| ipadstand-ramp-firmware | explained | 150 | 149 / 0 / 0 | 149 | 149/149 | {'comment': 447, 'label': 298} | 0 |
| ipadstand-ramp-nolabels | explained | 150 | 149 / 0 / 0 | 149 | no labels | {'comment': 447} | 0 |
| overhang-noramp-octoprint | identical | 31 | | | | | |
| overhang-ramp-firmware | explained | 31 | 30 / 0 / 0 | 30 | 30/30 | {'comment': 90, 'label': 60} | 0 |
| overhang-ramp-nolabels | explained | 31 | 30 / 0 / 0 | 30 | no labels | {'comment': 90} | 0 |
| pyramid-vase-noramp | identical | 198 | | | | | |
| pyramid-vase-ramp | **unexplained differences** | 198 | 179 / 0 / 0 | 179 | 179/179 | {'comment': 537} | 14 |
| seq-ramp-firmware | **unexplained differences** | 75 | 48 / 0 / 1 | 48 | 48/48 | {'comment': 144} | 24 |
| skirt3-ramp-firmware | **unexplained differences** | 25 | 22 / 0 / 0 | 22 | 22/22 | {'comment': 66, 'label': 44} | 2 |
| wipe_tower-mmu-noramp | identical | 188 | | | | | |
| wipe_tower-mmu | **unexplained differences** | 188 | 126 / 0 / 1 | 126 | 64/64; 62 before the skirt or the wipe tower | {'comment': 378, 'M74': 126, 'M104': 1} | 61 |

Totals: ... inside its block: 929, explained: 13, identical: 10, moved travels before an extrusion outside every block: 62, moved travels into an object: 929, unexplained differences: 6

Unexplained: extruder_idler-ramp-firmware, layer 19:
    @@ -15,3 +15,2 @@
     G1 X127.942 Y94.164 Z4.2
    -G1 X130.446 Y84.567 Z4.2
     ;AFTER_LAYER_CHANGE
    @@ -469,4 +468,4 @@
     G1 X119.018 Y82.486 E.09483
    +M73 P7 R43
     G1 F1329.958
    -M73 P7 R43
     M106 S252.45

Unexplained: extruder_idler-ramp-firmware, layer 104:
    @@ -15,3 +15,2 @@
     G1 X127.213 Y98.446 Z21.2
    -G1 X133.53 Y83.662 Z21.2
     ;AFTER_LAYER_CHANGE
    @@ -95,3 +94,3 @@
     ;WIDTH:0.45
    -G1 F3661
    +G1 F3722
     G1 X129.85 Y89.178 E.0614
    @@ -172,3 +171,3 @@

Unexplained: extruder_idler-ramp-firmware, layer 106:
    @@ -15,3 +15,2 @@
     G1 X127.67 Y97.927 Z21.6
    -G1 X133.607 Y83.652 Z21.6
     ;AFTER_LAYER_CHANGE
    @@ -92,3 +91,3 @@
     ;WIDTH:0.45
    -G1 F3521
    +G1 F3575
     G1 X129.997 Y88.846 E.0677
    @@ -163,3 +162,3 @@

Unexplained: extruder_idler-ramp-firmware, layer 107:
    @@ -15,3 +15,2 @@
     G1 X127.697 Y97.961 Z21.8
    -G1 X133.646 Y83.648 Z21.8
     ;AFTER_LAYER_CHANGE
    @@ -93,3 +92,3 @@
     ;WIDTH:0.45
    -G1 F3981
    +G1 F4048
     G1 X130.088 Y88.756 E.06769
    @@ -163,3 +162,3 @@

Unexplained: extruder_idler-ramp-firmware, layer 108:
    @@ -16,3 +16,2 @@
     G1 X126.562 Y100.863 Z22
    -G1 X133.684 Y83.643 Z22
     ;AFTER_LAYER_CHANGE
    @@ -97,3 +96,3 @@
     ;WIDTH:0.45
    -G1 F4286
    +G1 F4378
     G1 X130.143 Y88.7 E.06771
    @@ -155,3 +154,3 @@
