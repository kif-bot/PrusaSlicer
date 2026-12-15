| run | exit | wall s | start | loaded | sliced | exported | exit (last sample) | peak VmSize | peak RSS | peak threads | peak arenas |
|---|---|---|---|---|---|---|---|---|---|---|---|
| bin-297 | 0 | 43 | 0.31 / 0.26, 1 thr, 0 ar | 0.32 / 0.26, 1 thr, 0 ar | 2.71 / 1.95, 32 thr, 28 ar | 6.67 / 4.93, 32 thr, 29 ar | 6.67 / 4.93, 32 thr, 29 ar | 7.39 | 5.53 | 32 | 30 |
| bin-master-arena8 | 0 | 61 | 2.14 / 0.82, 99 thr, 10 ar | 2.20 / 0.89, 100 thr, 10 ar | 8.81 / 5.96, 100 thr, 93 ar | 9.40 / 6.43, 100 thr, 90 ar | 8.13 / 5.68, 98 thr, 91 ar | 9.65 | 6.73 | 100 | 93 |
| bin-master-lp0 | 0 | 89 | 2.87 / 0.56, 35 thr, 32 ar | 3.05 / 0.95, 37 thr, 34 ar | 4.28 / 2.77, 36 thr, 42 ar | 9.54 / 6.58, 36 thr, 112 ar | 8.83 / 6.13, 34 thr, 114 ar | 10.45 | 7.07 | 37 | 115 |
| bin-master-noctx | 0 | 115 | 2.51 / 0.31, 34 thr, 32 ar | 2.66 / 0.81, 34 thr, 34 ar | 4.12 / 2.64, 35 thr, 38 ar | 9.79 / 6.71, 35 thr, 100 ar | 6.38 / 4.46, 33 thr, 80 ar | 10.05 | 6.90 | 35 | 103 |
| bin-master-nothumb | 0 | 60 | 7.37 / 0.86, 99 thr, 95 ar | 7.55 / 0.95, 101 thr, 97 ar | 8.89 / 2.80, 100 thr, 108 ar | 14.56 / 6.00, 100 thr, 176 ar | 7.90 / 1.87, 3 thr, 105 ar | 15.00 | 6.47 | 101 | 179 |
| bin-master | 0 | 46 | 7.50 / 0.77, 99 thr, 97 ar | 7.61 / 0.94, 99 thr, 98 ar | 8.71 / 2.77, 100 thr, 103 ar | 13.86 / 6.52, 100 thr, 172 ar | 8.90 / 3.04, 98 thr, 106 ar | 14.83 | 7.02 | 100 | 175 |
| bin-proto-nothumb | 0 | 39 | 2.98 / 0.94, 35 thr, 32 ar | 2.98 / 0.94, 35 thr, 32 ar | 4.34 / 2.84, 36 thr, 41 ar | 10.07 / 6.77, 36 thr, 109 ar | 8.05 / 5.51, 34 thr, 101 ar | 10.45 | 7.04 | 36 | 112 |
| bin-proto | 0 | 41 | 2.93 / 0.72, 35 thr, 33 ar | 3.11 / 0.95, 36 thr, 35 ar | 4.41 / 2.89, 36 thr, 43 ar | 10.11 / 6.78, 35 thr, 112 ar | 7.91 / 5.38, 34 thr, 99 ar | 10.28 | 7.13 | 36 | 113 |
| bin60-297 | 0 | 131 | 0.32 / 0.26, 1 thr, 0 ar | 0.32 / 0.26, 1 thr, 0 ar | 3.09 / 2.52, 32 thr, 19 ar | 17.97 / 12.89, 32 thr, 21 ar | 16.34 / 12.25, 32 thr, 22 ar | 18.40 | 13.74 | 32 | 27 |
| bin60-master-lp0 | 0 | 125 | 2.88 / 0.91, 35 thr, 31 ar | 2.99 / 0.94, 35 thr, 32 ar | 4.68 / 3.27, 36 thr, 45 ar | 22.38 / 15.81, 36 thr, 282 ar | 9.40 / 6.71, 33 thr, 121 ar | 22.99 | 16.33 | 36 | 289 |
| bin60-master-noctx | 0 | 124 | 2.60 / 0.81, 35 thr, 33 ar | 2.66 / 0.82, 36 thr, 34 ar | 4.52 / 3.09, 35 thr, 44 ar | 21.93 / 15.76, 35 thr, 257 ar | 4.42 / 3.26, 32 thr, 46 ar | 22.63 | 16.23 | 36 | 260 |
| bin60-master-nothumb | bad_alloc | 88 | 7.37 / 0.61, 99 thr, 95 ar | 7.48 / 0.94, 99 thr, 96 ar | 9.23 / 3.27, 100 thr, 107 ar | - | 9.07 / 3.16, 98 thr, 105 ar | 23.99 | 13.66 | 100 | 323 |
| bin60-master | bad_alloc | 90 | 7.46 / 0.93, 99 thr, 96 ar | 7.49 / 0.95, 99 thr, 96 ar | 9.19 / 3.30, 100 thr, 107 ar | - | 8.31 / 2.74, 29 thr, 101 ar | 24.00 | 13.74 | 100 | 324 |
| bin60-proto-nothumb | 0 | 153 | 2.86 / 0.23, 35 thr, 30 ar | 3.05 / 0.95, 37 thr, 32 ar | 4.80 / 3.33, 36 thr, 44 ar | 22.42 / 16.51, 36 thr, 283 ar | 12.74 / 9.24, 34 thr, 171 ar | 23.27 | 17.07 | 37 | 288 |
| bin60-proto | 0 | 135 | 2.87 / 0.91, 35 thr, 30 ar | 3.05 / 0.95, 37 thr, 32 ar | 4.91 / 3.37, 36 thr, 42 ar | 22.54 / 15.93, 36 thr, 264 ar | 4.18 / 2.89, 23 thr, 35 ar | 23.14 | 16.33 | 37 | 265 |
| cube-297 | 0 | 1 | 0.32 / 0.26, 1 thr, 0 ar | 1.32 / 0.27, 32 thr, 14 ar | - | - | 1.32 / 0.27, 32 thr, 14 ar | 1.32 | 0.27 | 32 | 14 |
| cube-master-lp0 | 0 | 3 | 2.87 / 0.74, 35 thr, 32 ar | 2.98 / 0.93, 36 thr, 33 ar | 3.01 / 0.97, 34 thr, 33 ar | 3.01 / 0.97, 34 thr, 33 ar | 3.01 / 0.97, 34 thr, 33 ar | 3.01 | 0.97 | 36 | 33 |
| cube-master-noctx-thumb | 0 | 2 | 2.60 / 0.82, 35 thr, 33 ar | 2.60 / 0.81, 34 thr, 33 ar | 2.60 / 0.81, 33 thr, 33 ar | 2.60 / 0.81, 33 thr, 33 ar | 2.60 / 0.81, 33 thr, 33 ar | 2.60 | 0.82 | 35 | 33 |
| cube-master-noctx | 0 | 2 | 2.59 / 0.81, 34 thr, 33 ar | 2.66 / 0.81, 35 thr, 34 ar | 2.67 / 0.82, 33 thr, 34 ar | 2.67 / 0.82, 33 thr, 34 ar | 2.67 / 0.80, 33 thr, 34 ar | 2.67 | 0.82 | 35 | 34 |
| cube-master-nothumb | 0 | 4 | 7.43 / 0.63, 99 thr, 96 ar | 7.60 / 0.93, 99 thr, 98 ar | 7.67 / 0.94, 100 thr, 99 ar | 7.67 / 0.94, 98 thr, 99 ar | 7.67 / 0.94, 98 thr, 99 ar | 7.67 | 0.94 | 100 | 99 |
| cube-master | 0 | 3 | 7.37 / 0.88, 99 thr, 95 ar | 7.54 / 0.94, 99 thr, 97 ar | 7.58 / 0.98, 100 thr, 96 ar | 7.58 / 0.98, 100 thr, 96 ar | 7.58 / 0.98, 98 thr, 96 ar | 7.58 | 0.98 | 100 | 97 |
| cube-mk4-master | 0 | 4 | 7.37 / 0.59, 99 thr, 95 ar | 7.55 / 0.94, 100 thr, 97 ar | 7.57 / 0.98, 100 thr, 97 ar | 7.57 / 0.98, 98 thr, 97 ar | 7.57 / 0.98, 98 thr, 97 ar | 7.57 | 0.98 | 100 | 97 |
| cube-mk4-proto | 0 | 3 | 2.87 / 0.72, 35 thr, 31 ar | 2.97 / 0.93, 35 thr, 32 ar | 3.01 / 0.97, 34 thr, 32 ar | 3.01 / 0.97, 34 thr, 32 ar | 3.01 / 0.97, 34 thr, 32 ar | 3.01 | 0.97 | 36 | 32 |
| cube-proto-lp4 | 0 | 3 | 3.45 / 0.52, 43 thr, 40 ar | 3.57 / 0.96, 44 thr, 40 ar | 3.59 / 0.98, 43 thr, 40 ar | 3.59 / 0.98, 43 thr, 40 ar | 3.59 / 0.98, 42 thr, 40 ar | 3.59 | 0.98 | 44 | 41 |
| cube-proto-nothumb | 0 | 3 | 2.87 / 0.68, 35 thr, 31 ar | 3.04 / 0.94, 35 thr, 33 ar | 3.04 / 0.95, 34 thr, 33 ar | 3.04 / 0.95, 34 thr, 33 ar | 3.04 / 0.95, 34 thr, 33 ar | 3.04 | 0.95 | 36 | 33 |
| cube-proto | 0 | 3 | 2.86 / 0.74, 35 thr, 32 ar | 2.98 / 0.93, 35 thr, 33 ar | 3.01 / 0.97, 34 thr, 33 ar | 3.01 / 0.97, 34 thr, 33 ar | 3.01 / 0.97, 34 thr, 33 ar | 3.01 | 0.97 | 36 | 33 |
| warmup | 0 | 4 | 7.59 / 0.27, 102 thr, 99 ar | 7.77 / 0.98, 102 thr, 101 ar | 7.81 / 1.01, 103 thr, 101 ar | 7.81 / 1.02, 101 thr, 101 ar | 7.74 / 1.01, 101 thr, 100 ar | 7.81 | 1.02 | 103 | 101 |

- bin-297: loaded: 1 slic3r_main; exported: 31 slic3r_tbb, 1 slic3r_main
- bin-master-arena8: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 36 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- bin-master-lp0: loaded: 36 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- bin-master-noctx: loaded: 34 slic3r-app-laun; exported: 31 slic3r_tbb, 4 slic3r-app-laun
- bin-master-nothumb: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 36 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- bin-master: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 36 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- bin-proto-nothumb: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- bin-proto: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- bin60-297: loaded: 1 slic3r_main; exported: 31 slic3r_tbb, 1 slic3r_main
- bin60-master-lp0: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- bin60-master-noctx: loaded: 36 slic3r-app-laun; exported: 31 slic3r_tbb, 4 slic3r-app-laun
- bin60-master-nothumb: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 34 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- bin60-master: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 34 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- bin60-proto-nothumb: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- bin60-proto: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- cube-297: loaded: 32 slic3r_main; exported: 32 slic3r_main
- cube-master-lp0: loaded: 35 slic3r-app-laun, 1 slic3r-:disk$; exported: 35 slic3r-app-laun, 1 slic3r-:disk$
- cube-master-noctx-thumb: loaded: 34 slic3r-app-laun; exported: 31 slic3r_tbb, 2 slic3r-app-laun
- cube-master-noctx: loaded: 35 slic3r-app-laun; exported: 35 slic3r-app-laun
- cube-master-nothumb: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 36 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- cube-master: loaded: 66 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 36 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- cube-mk4-master: loaded: 67 slic3r-app-laun, 32 llvmpipe, 1 slic3r-:disk$; exported: 34 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 1 slic3r-:disk$
- cube-mk4-proto: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 4 slic3r-app-laun, 1 slic3r-:disk$
- cube-proto-lp4: loaded: 39 slic3r-app-laun, 4 llvmpipe, 1 slic3r-:disk$; exported: 39 slic3r-app-laun, 4 llvmpipe, 1 slic3r-:disk$
- cube-proto-nothumb: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 34 slic3r-app-laun, 1 slic3r-:disk$
- cube-proto: loaded: 34 slic3r-app-laun, 1 slic3r-:disk$; exported: 31 slic3r_tbb, 2 slic3r-app-laun, 1 slic3r-:disk$
- warmup: loaded: 66 slic3r-app-laun, 32 llvmpipe, 4 slic3r-:disk$; exported: 34 slic3r-app-laun, 32 llvmpipe, 31 slic3r_tbb, 4 slic3r-:disk$
