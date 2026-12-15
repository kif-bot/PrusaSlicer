# #176 G-code comparison

| case | base = rerun (variance) | base = head |
|---|---|---|
| c176_bulgebox_arachne | yes | yes |
| c176_bulgebox_classic | yes | yes |
| c176_cyl_arachne | yes | yes |
| c176_cyl_classic | yes | yes |
| c176_frames_arachne | yes | yes |
| c176_frames_classic | yes | yes |
| c176_frames_r30_arachne | yes | yes |
| c176_frames_r30_classic | yes | yes |
| c176_gear_arachne | yes | yes |
| c176_gear_classic | yes | yes |
| c176_hooks_arachne | yes | yes |
| c176_hooks_classic | yes | yes |
| c176_lattice_arachne | yes | **changed** |
| c176_lattice_classic | yes | yes |
| c176_necks_arachne | yes | **changed** |
| c176_necks_classic | yes | yes |
| c176_ring_arachne | yes | yes |
| c176_ring_classic | yes | yes |
| c176_sqframe_arachne | yes | yes |
| c176_sqframe_classic | yes | yes |
| c176_taperfin_arachne | yes | **changed** |
| c176_taperfin_classic | yes | yes |
| c176_tubes_r0_arachne | yes | yes |
| c176_tubes_r0_classic | yes | yes |
| c176_tubes_r5_arachne | yes | yes |
| c176_tubes_r5_classic | yes | yes |
| c176_walls_r0_arachne | yes | yes |
| c176_walls_r0_classic | yes | yes |
| c176_walls_r0_full_arachne | yes | yes |
| c176_walls_r0_full_classic | yes | yes |
| c176_walls_r45_arachne | yes | yes |
| c176_walls_r45_classic | yes | yes |
| c176_walls_r5_arachne | yes | yes |
| c176_walls_r5_classic | yes | yes |
| c176_wedge_arachne | yes | **changed** |
| c176_wedge_classic | yes | yes |

32 of 36 files identical outside the volatile lines; changed: c176_lattice_arachne, c176_necks_arachne, c176_taperfin_arachne, c176_wedge_arachne

## Changed outputs

Per output: the changed regions (changed moves within 2 mm of each other, per layer), summed or taken over all of them. Base -> head.

| case | layers | regions | largest pocket (mm²) | pockets in total (mm²) | double coverage (mm²) | min width (mm) |
|---|---|---|---|---|---|---|
| c176_lattice_arachne | 14 | 57 | 0.066 → 0.066 | 0.610 → 0.610 | 21.938 → 21.938 | 0.329 → 0.329 |
| c176_necks_arachne | 0 | 0 | - | - | - | - |
| c176_taperfin_arachne | 8 | 16 | 0.012 → 0.012 | 0.023 → 0.023 | 1.593 → 1.593 | 0.318 → 0.318 |
| c176_wedge_arachne | 19 | 38 | 0.000 → 0.000 | 0.000 → 0.000 | 13.819 → 13.819 | 0.363 → 0.363 |
