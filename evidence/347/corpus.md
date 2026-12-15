| case | model | G-code toolpaths | Skirt/Brim mm base -> head | innermost brim stand-off mm base -> head | its length > 1 mm from print, mm | Skirt/Brim extents head (base) |
|---|---|---|---|---|---|---|
| cube-brim | 10 mm cube, brim 5 | identical | 533.8 | 0.49 | 0.0 | x 115.76..134.24 y 95.77..114.24 |
| cube-brim-classic | same, Classic perimeters | identical | 533.8 | 0.49 | 0.0 | x 115.76..134.24 y 95.77..114.24 |
| cube-brim-skirt | cube, brim 5 + skirt | identical | 708.1 | 0.49 | 0.0 | x 112.41..137.59 y 92.41..117.59 |
| cube-nobrim-skirt | cube, no brim, skirt | identical | 110.4 | 2.66 | 53.8 | x 117.31..132.69 y 97.31..112.69 |
| cube-x3 | 3 instances, brim + skirt | identical | 1522.3 | 0.49 | 0.0 | x 104.87..145.13 y 84.87..125.13 |
| tt-inner | tube in tube, inner+outer brim 3 | identical | 1189.9 | 0.40 | 0.0 | x 107.59..142.41 y 87.59..122.41 |
| tt-inner-classic | same, Classic | identical | 1189.9 | 0.40 | 0.0 | x 107.59..142.41 y 87.59..122.41 |
| tt-inner-x2 | same, 2 instances | identical | 2379.7 | 0.40 | 0.0 | x 89.67..160.34 y 87.59..122.41 |
| mush-support | mushroom with support, brim + skirt | identical | 436.0 | 0.49 | 0.0 | x 105.79..144.21 y 85.79..124.21 |
| duplo-n3 | #348 reporter project (duplo), 3 instances | identical | 6520.4 | 0.66 | 0.0 | x 73.11..156.88 y 62.48..167.50 |
| oo-n2 | #348 reporter project (oo), 2 instances | identical | 2847.8 | 0.31 | 0.0 | x 65.10..164.73 y 91.30..138.84 |
| duplo-n1-classic | duplo, Classic | identical | 2177.3 | 0.66 | 0.0 | x 73.11..110.89 y 62.48..115.07 |
| tri90 | triangle prism, apex 90 deg (45 deg corners) | identical | 1166.0 | 0.67 | 0.0 | x 110.85..140.67 y 79.44..130.55 |
| tri90-classic | same, Classic | identical | 1166.0 | 0.66 | 0.0 | x 110.85..140.67 y 79.44..130.55 |
| tri60 | triangle prism, 60 deg corners | identical | 1029.6 | 0.64 | 0.0 | x 109.45..143.73 y 85.89..124.11 |
| tri60-classic | same, Classic | identical | 1029.6 | 0.64 | 0.0 | x 109.45..143.73 y 85.89..124.11 |
| tri45 | apex 45 deg | identical | 965.6 | 0.67 | 0.0 | x 109.24..145.52 y 89.37..120.64 |
| tri45-classic | same, Classic | identical | 965.6 | 0.66 | 0.0 | x 109.24..145.52 y 89.37..120.64 |
| tri90-n06 | same, 0.6 mm nozzle | identical | 824.7 | 1.11 | 1.2 | x 75.29..114.60 y 75.29..114.60 |
| tri60-n06 | same, 0.6 mm nozzle | identical | 731.5 | 1.15 | 1.4 | x 73.31..111.24 y 73.30..111.07 |
| tri45-n06 | same, 0.6 mm nozzle | identical | 684.5 | 1.10 | 0.6 | x 72.31..109.02 y 72.30..109.01 |
| tri30 | apex 30 deg | identical | 892.0 | 0.98 | 0.0 | x 106.22..143.73 y 93.06..116.95 |
| tri30-classic | same, Classic | identical | 892.0 | 0.93 | 0.0 | x 106.22..143.73 y 93.06..116.95 |
| tri30-n06 | same, 0.6 mm nozzle | **changed** (Skirt/Brim only) | 632.9 -> 632.0 | 1.60 -> 1.54 | 1.8 -> 1.7 | x 71.78..106.71 y 71.78..106.71 (x 71.73..106.71 y 71.72..106.71) |
| tri20 | apex 20 deg | **changed** (Skirt/Brim only) | 841.0 -> 834.4 | 1.38 -> 1.01 | 0.9 -> 0.0 | x 106.37..144.01 y 95.58..114.41 (x 105.99..144.01 y 95.58..114.42) |
| tri20-classic | same, Classic | **changed** (Skirt/Brim only) | 841.0 -> 834.7 | 1.36 -> 1.01 | 0.9 -> 0.0 | x 106.35..144.01 y 95.58..114.41 (x 105.99..144.01 y 95.58..114.42) |
| tri20-n06 | same, 0.6 mm nozzle | **changed** (Skirt/Brim only) | 597.1 -> 589.1 | 2.22 -> 1.55 | 2.5 -> 1.7 | x 71.89..105.05 y 71.88..105.05 (x 71.48..105.05 y 71.49..105.05) |
| r347-3mf | #347 reporter project (MINI 0.4) | **changed** (Skirt/Brim only) | 3232.5 -> 3158.9 | 4.44 -> 0.75 | 1.2 -> 0.0 | x 31.96..148.92 y 28.42..141.95 (x 31.96..151.59 y 28.42..144.51) |
| r347-n06 | same project, 0.6 mm nozzle copy | **changed** (Skirt/Brim only) | 2271.2 -> 2202.5 | 6.12 -> 1.18 | 1.6 -> 1.0 | x 31.70..148.31 y 28.16..141.37 (x 31.70..151.84 y 28.16..144.79) |
| r347-mk4 | #347 wedge STL, MK4 | **changed** (Skirt/Brim only) | 3233.5 -> 3166.3 | 4.11 -> 0.75 | 1.0 -> 0.0 | x 65.25..182.48 y 46.97..160.76 (x 65.25..184.89 y 46.97..163.11) |
| r347-mk4-classic | same, Classic | **changed** (Skirt/Brim only) | 3233.5 -> 2957.2 | 14.99 -> 1.02 | 1.0 -> 0.6 | x 65.25..174.96 y 46.97..153.50 (x 65.25..184.89 y 46.97..163.11) |
| r347-mk4-skirt | same, brim 5 + skirt 3 mm | **changed** (Skirt/Brim only) | 3598.4 -> 3521.9 | 4.11 -> 0.75 | 1.0 -> 0.0 | x 61.33..186.38 y 43.09..164.70 (x 61.33..190.49 y 43.09..168.69) |
| w347 | own 40 mm wedge, MK4 | **changed** (Skirt/Brim only) | 1042.6 -> 1026.3 | 1.92 -> 1.00 | 1.4 -> 0.0 | x 101.78..149.23 y 95.78..114.22 (x 100.80..149.23 y 95.78..114.22) |
