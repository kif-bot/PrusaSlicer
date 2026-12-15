### Tip stand-off by factor

Innermost brim path: farthest point from the printed footprint / its length farther than 1 mm; brim length (mm).

| factor | reporter 0.4 mm | brim mm | reporter 0.6 mm | brim mm | own 40 mm wedge 0.4 mm | brim mm |
|---|---|---|---|---|---|---|
| base | 4.44 / 1.2 | 3232.5 | 6.12 / 1.6 | 2271.2 | 1.92 / 1.4 | 1042.6 |
| 0.5 | 0.49 / 0.0 | 3151.0 | 0.80 / 0.0 | 2194.2 | 0.63 / 0.0 | 1018.6 |
| 0.75 | 0.49 / 0.0 | 3153.0 | 0.80 / 0.0 | 2196.3 | 0.72 / 0.0 | 1021.0 |
| 1.0 | 0.55 / 0.0 | 3155.0 | 0.88 / 0.0 | 2198.3 | 0.81 / 0.0 | 1022.7 |
| 1.25 | 0.65 / 0.0 | 3156.9 | 1.03 / 0.3 | 2200.4 | 0.91 / 0.0 | 1024.5 |
| 1.5 | 0.75 / 0.0 | 3158.9 | 1.18 / 1.0 | 2202.5 | 1.00 / 0.0 | 1026.3 |
| 2.0 | 0.95 / 0.0 | 3162.8 | 1.48 / 1.4 | 2206.6 | 1.21 / 0.8 | 1029.8 |

### Corners: brim unchanged against base?

Isosceles triangle prisms with the given apex angle (the other two corners are (180 - apex) / 2).

| case | 0.5 | 0.75 | 1.0 | 1.25 | 1.5 |
|---|---|---|---|---|---|
| tri20 | changed (-14.1 mm brim) | changed (-11.6 mm brim) | changed (-10.0 mm brim) | changed (-8.3 mm brim) | changed (-6.6 mm brim) |
| tri30 | changed (-6.7 mm brim) | changed (-4.5 mm brim) | changed (-2.9 mm brim) | changed (-1.6 mm brim) | same |
| tri45 | changed (-3.0 mm brim) | changed (-0.8 mm brim) | same | same | same |
| tri60 | changed (-4.6 mm brim) | changed (-1.6 mm brim) | changed (-0.6 mm brim) | same | same |
| tri90 | changed (-2.4 mm brim) | same | same | same | same |
| tri20-classic | changed (-13.7 mm brim) | changed (-11.3 mm brim) | changed (-9.6 mm brim) | changed (-7.9 mm brim) | changed (-6.2 mm brim) |
| tri30-classic | changed (-6.1 mm brim) | changed (-4.1 mm brim) | changed (-2.4 mm brim) | changed (-1.1 mm brim) | same |
| tri45-classic | changed (-2.9 mm brim) | changed (-0.8 mm brim) | same | same | same |
| tri60-classic | changed (-4.6 mm brim) | changed (-1.6 mm brim) | changed (-0.6 mm brim) | same | same |
| tri90-classic | changed (-2.3 mm brim) | same | same | same | same |
| tri20-n06 | - | changed (-13.2 mm brim) | changed (-11.5 mm brim) | changed (-9.7 mm brim) | changed (-8.0 mm brim) |
| tri30-n06 | - | changed (-5.6 mm brim) | changed (-3.7 mm brim) | changed (-2.3 mm brim) | changed (-0.9 mm brim) |
| tri45-n06 | - | changed (-1.4 mm brim) | same | same | same |
| tri60-n06 | - | changed (-2.3 mm brim) | changed (-1.3 mm brim) | same | same |
| tri90-n06 | - | changed (-3.1 mm brim) | changed (-1.5 mm brim) | changed (-0.5 mm brim) | same |
