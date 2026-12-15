# #176 G-code comparison

| case | base = rerun (variance) | base = head |
|---|---|---|
| c176_bulgebox_arachne | yes | yes |
| c176_bulgebox_classic | yes | yes |
| c176_cyl_arachne | yes | yes |
| c176_cyl_classic | yes | yes |
| c176_frames_arachne | yes | yes |
| c176_frames_classic | yes | yes |
| c176_frames_r30_arachne | yes | **changed** |
| c176_frames_r30_classic | yes | yes |
| c176_gear_arachne | yes | yes |
| c176_gear_classic | yes | yes |
| c176_hooks_arachne | yes | **changed** |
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
| c176_tubes_r5_arachne | yes | **changed** |
| c176_tubes_r5_classic | yes | yes |
| c176_walls_r0_arachne | yes | yes |
| c176_walls_r0_classic | yes | yes |
| c176_walls_r0_full_arachne | yes | yes |
| c176_walls_r0_full_classic | yes | yes |
| c176_walls_r45_arachne | yes | **changed** |
| c176_walls_r45_classic | yes | yes |
| c176_walls_r5_arachne | yes | **changed** |
| c176_walls_r5_classic | yes | yes |
| c176_wedge_arachne | yes | yes |
| c176_wedge_classic | yes | yes |

28 of 36 files identical outside the volatile lines; changed: c176_frames_r30_arachne, c176_hooks_arachne, c176_lattice_arachne, c176_necks_arachne, c176_taperfin_arachne, c176_tubes_r5_arachne, c176_walls_r45_arachne, c176_walls_r5_arachne

## Changed outputs

Per output: the changed regions (changed moves within 2 mm of each other, per layer), summed or taken over all of them. Base -> head.

| case | layers | regions | largest pocket (mm²) | pockets in total (mm²) | double coverage (mm²) | min width (mm) |
|---|---|---|---|---|---|---|
| c176_frames_r30_arachne | 1 | 2 | 0.000 → 0.000 | 0.000 → 0.000 | 0.003 → 0.003 | 0.893 → 0.893 |
| c176_hooks_arachne | 19 | 339 | 0.000 → 0.000 | 0.000 → 0.000 | 0.513 → 0.513 | 0.319 → 0.319 |
| c176_lattice_arachne | 12 | 12 | 0.068 → 0.068 | 0.472 → 0.472 | 1.999 → 1.999 | 0.374 → 0.374 |
| c176_necks_arachne | 0 | 0 | - | - | - | - |
| c176_taperfin_arachne | 1 | 2 | 0.000 → 0.000 | 0.000 → 0.000 | 0.051 → 0.051 | 0.407 → 0.407 |
| c176_tubes_r5_arachne | 0 | 0 | - | - | - | - |
| c176_walls_r45_arachne | 6 | 12 | 0.000 → 0.000 | 0.000 → 0.000 | 0.000 → 0.000 | 0.396 → 0.396 |
| c176_walls_r5_arachne | 1 | 2 | 0.000 → 0.000 | 0.000 → 0.000 | 0.000 → 0.000 | 0.529 → 0.529 |
