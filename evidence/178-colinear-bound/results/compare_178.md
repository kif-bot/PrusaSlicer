# #178 G-code comparison

## Corpus subset

| case | before = rerun (variance) | before = after |
|---|---|---|
| c178_arc_r0.00625_arachne | yes | **changed** |
| c178_arc_r0.00625_classic | yes | yes |
| c178_arc_r0.0125_arachne | yes | **changed** |
| c178_arc_r0.0125_classic | yes | yes |
| c178_arc_r0.025_arachne | yes | yes |
| c178_arc_r0.025_classic | yes | yes |
| c178_arc_r0.0625_arachne | yes | yes |
| c178_arc_r0.0625_classic | yes | yes |
| c178_bulgebox_arachne | yes | yes |
| c178_bulgebox_classic | yes | yes |
| c178_cyl_arachne | yes | yes |
| c178_cyl_classic | yes | yes |
| c178_cyl_r0.0625_arachne | yes | yes |
| c178_cyl_r0.0625_classic | yes | yes |
| c178_gear_arachne | yes | yes |
| c178_gear_classic | yes | yes |
| c178_gear_r0.0625_arachne | yes | yes |
| c178_gear_r0.0625_classic | yes | yes |
| c178_hooks_arachne | yes | yes |
| c178_hooks_classic | yes | yes |
| c178_lat_r0.0625_arachne | yes | yes |
| c178_lat_r0.0625_classic | yes | yes |
| c178_lattice_arachne | yes | yes |
| c178_lattice_classic | yes | yes |
| c178_necks_arachne | yes | yes |
| c178_necks_classic | yes | yes |
| c178_ring_arachne | yes | yes |
| c178_ring_classic | yes | yes |
| c178_sqframe_arachne | yes | yes |
| c178_sqframe_classic | yes | yes |
| c178_taperfin_arachne | yes | yes |
| c178_taperfin_classic | yes | yes |
| c178_tubes_r0_arachne | yes | yes |
| c178_tubes_r0_classic | yes | yes |
| c178_tubes_r5_arachne | yes | yes |
| c178_tubes_r5_classic | yes | yes |
| c178_walls_r0_arachne | yes | yes |
| c178_walls_r0_classic | yes | yes |
| c178_walls_r0_full_arachne | yes | yes |
| c178_walls_r0_full_classic | yes | yes |
| c178_walls_r45_arachne | yes | yes |
| c178_walls_r45_classic | yes | yes |
| c178_walls_r5_arachne | yes | yes |
| c178_walls_r5_classic | yes | yes |
| c178_wedge_arachne | yes | yes |
| c178_wedge_classic | yes | yes |

44 of 46 files byte-identical outside the volatile lines; changed: c178_arc_r0.00625_arachne, c178_arc_r0.0125_arachne

## Arc-bar sweep (layer z = 2.0, arc side |x| < 70 mm)

| model | generator | identical | arc segments before | longest before (mm) | max dev before (mm) | arc segments after | longest after (mm) | max dev after (mm) |
|---|---|---|---|---|---|---|---|---|
| R = 1000 mm | arachne | yes | 38 | 6.76 | 0.0085 | 38 | 6.76 | 0.0085 |
| R = 1500 mm | arachne | yes | 31 | 8.25 | 0.0076 | 31 | 8.25 | 0.0076 |
| R = 1875 mm | arachne | yes | 23 | 17.26 | 0.0234 | 23 | 17.26 | 0.0234 |
| R = 1875 mm | classic | yes | 31 | 8.25 | 0.0063 | 31 | 8.25 | 0.0063 |
| R = 2500 mm | arachne | yes | 15 | 17.55 | 0.0178 | 15 | 17.55 | 0.0178 |
| R = 3000 mm | arachne | yes | 15 | 17.55 | 0.0149 | 15 | 17.55 | 0.0149 |
| R = 3250 mm | arachne | yes | 15 | 17.55 | 0.0139 | 15 | 17.55 | 0.0139 |
| R = 3500 mm | arachne | no | 13 | 26.85 | 0.0284 | 15 | 26.55 | 0.0281 |
| R = 3750 mm | arachne | no | 13 | 35.85 | 0.0460 | 15 | 17.55 | 0.0121 |
| R = 4000 mm | arachne | no | 7 | 36.15 | 0.0441 | 15 | 17.55 | 0.0113 |
| R = 4000 mm | classic | no | 15 | 17.55 | 0.0113 | 15 | 17.55 | 0.0113 |
| R = 5000 mm | arachne | no | 7 | 36.15 | 0.0351 | 15 | 17.55 | 0.0093 |
| R = 7500 mm | arachne | no | 3 | 73.43 | 0.0938 | 7 | 36.15 | 0.0236 |
| R = 10000 mm | arachne | no | 3 | 73.43 | 0.0702 | 7 | 36.15 | 0.0180 |
| R = 10000 mm | classic | no | 15 | 17.55 | 0.0048 | 15 | 17.55 | 0.0048 |
| R = 20000 mm | arachne | no | 1 | 148.20 | 0.1403 | 7 | 36.15 | 0.0090 |
| R = 50000 mm | arachne | no | 1 | 148.20 | 0.0561 | 3 | 73.59 | 0.0137 |
