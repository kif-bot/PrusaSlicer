# #176 G-code comparison

| case | base = rerun (variance) | base = head |
|---|---|---|
| c176_bulgebox_arachne | yes | **changed** |
| c176_bulgebox_classic | yes | yes |
| c176_cyl_arachne | yes | **changed** |
| c176_cyl_classic | yes | **changed** |
| c176_frames_arachne | yes | **changed** |
| c176_frames_classic | yes | yes |
| c176_frames_r30_arachne | yes | **changed** |
| c176_frames_r30_classic | yes | yes |
| c176_gear_arachne | yes | **changed** |
| c176_gear_classic | yes | **changed** |
| c176_hooks_arachne | yes | **changed** |
| c176_hooks_classic | yes | yes |
| c176_lattice_arachne | yes | **changed** |
| c176_lattice_classic | yes | **changed** |
| c176_necks_arachne | yes | **changed** |
| c176_necks_classic | yes | **changed** |
| c176_ring_arachne | yes | yes |
| c176_ring_classic | yes | yes |
| c176_sqframe_arachne | yes | yes |
| c176_sqframe_classic | yes | yes |
| c176_taperfin_arachne | yes | **changed** |
| c176_taperfin_classic | yes | yes |
| c176_tubes_r0_arachne | yes | **changed** |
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
| c176_wedge_arachne | yes | **changed** |
| c176_wedge_classic | yes | yes |

18 of 36 files identical outside the volatile lines; changed: c176_bulgebox_arachne, c176_cyl_arachne, c176_cyl_classic, c176_frames_arachne, c176_frames_r30_arachne, c176_gear_arachne, c176_gear_classic, c176_hooks_arachne, c176_lattice_arachne, c176_lattice_classic, c176_necks_arachne, c176_necks_classic, c176_taperfin_arachne, c176_tubes_r0_arachne, c176_tubes_r5_arachne, c176_walls_r45_arachne, c176_walls_r5_arachne, c176_wedge_arachne

## Changed outputs

Per output: the changed regions (changed moves within 2 mm of each other, per layer), summed or taken over all of them. Base -> head.

| case | layers | regions | largest pocket (mm²) | pockets in total (mm²) | double coverage (mm²) | min width (mm) |
|---|---|---|---|---|---|---|
| c176_bulgebox_arachne | 1 | 4 | 0.152 → 0.040 | 1.398 → 0.072 | 0.284 → 1.124 | 0.350 → 0.150 |
| c176_cyl_arachne | 6 | 24 | 0.144 → 0.115 | 4.150 → 1.785 | 6.991 → 10.291 | 0.340 → 0.161 |
| c176_cyl_classic | 6 | 27 | 0.250 → 0.242 | 5.983 → 2.850 | 1.678 → 2.968 | 0.340 → 0.152 |
| c176_frames_arachne | 15 | 120 | 0.319 → 0.115 | 48.665 → 15.333 | 15.512 → 19.618 | 0.743 → 0.368 |
| c176_frames_r30_arachne | 15 | 120 | 0.314 → 0.115 | 48.832 → 15.550 | 14.616 → 19.714 | 0.743 → 0.368 |
| c176_gear_arachne | 6 | 54 | 0.084 → 0.054 | 14.426 → 10.696 | 50.958 → 60.285 | 0.339 → 0.120 |
| c176_gear_classic | 6 | 52 | 0.321 → 0.108 | 11.752 → 6.961 | 3.500 → 6.118 | 0.340 → 0.151 |
| c176_hooks_arachne | 1 | 4 | 0.030 → 0.020 | 0.111 → 0.060 | 0.062 → 0.083 | 0.324 → 0.256 |
| c176_lattice_arachne | 7 | 105 | 0.216 → 0.089 | 11.195 → 4.576 | 23.185 → 27.940 | 0.339 → 0.160 |
| c176_lattice_classic | 7 | 73 | 0.206 → 0.131 | 8.872 → 6.490 | 0.855 → 1.782 | 0.058 → 0.058 |
| c176_necks_arachne | 8 | 153 | 0.930 → 0.930 | 23.350 → 17.929 | 66.224 → 77.449 | 0.335 → 0.113 |
| c176_necks_classic | 8 | 154 | 0.967 → 0.967 | 36.781 → 28.896 | 24.170 → 32.763 | 0.057 → 0.057 |
| c176_taperfin_arachne | 9 | 30 | 0.049 → 0.049 | 1.571 → 1.038 | 4.956 → 8.555 | 0.340 → 0.163 |
| c176_tubes_r0_arachne | 7 | 77 | 0.268 → 0.255 | 10.899 → 5.674 | 26.439 → 28.271 | 0.382 → 0.147 |
| c176_tubes_r5_arachne | 7 | 77 | 0.270 → 0.256 | 12.820 → 6.877 | 24.718 → 26.328 | 0.382 → 0.146 |
| c176_walls_r45_arachne | 1 | 11 | 0.000 → 0.000 | 0.000 → 0.000 | 0.000 → 0.000 | 0.457 → 0.411 |
| c176_walls_r5_arachne | 1 | 9 | 0.000 → 0.000 | 0.000 → 0.000 | 0.000 → 0.000 | 0.457 → 0.411 |
| c176_wedge_arachne | 7 | 7 | 0.000 → 0.000 | 0.000 → 0.000 | 2.835 → 2.493 | 0.362 → 0.172 |
