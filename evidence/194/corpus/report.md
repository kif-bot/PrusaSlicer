# #194 corpus: before (base) vs after (head)

| case | identical | bed_temperature_extruder | initial tool | first bed temperature (M140/M190) | tool changes | total filament [g] | wipe tower filament [g] |
|---|---|---|---|---|---|---|---|
| d194 | no | 0 | T0 -> T1 | 80 -> 60 | 53 -> 54 | 4.57 -> 4.57 | 0.00 -> 0.00 |
| d194m | no | 0 | T0 -> T1 | 80 -> 60 | 80 -> 80 | 3.34 -> 3.34 | 0.00 -> 0.00 |
| d194n | yes | 0 | T0 -> T0 | 80 -> 80 | 53 -> 53 | 4.53 -> 4.53 | 0.00 -> 0.00 |
| d194r | yes | 0 | T0 -> T0 | 80 -> 80 | 54 -> 54 | 4.61 -> 4.61 | 0.00 -> 0.00 |
| d194s | no | 0 | T0 -> T1 | 80 -> 60 | 53 -> 54 | 4.63 -> 4.62 | 0.00 -> 0.00 |
| d194seq | yes | 0 | T0 -> T0 | 80 -> 80 | 55 -> 55 | 4.57 -> 4.57 | 0.00 -> 0.00 |
| d194w | no | 0 | T0 -> T1 | 80 -> 60 | 41 -> 40 | 7.45 -> 7.39 | 2.89 -> 2.83 |
| d194z | yes | 0 | T1 -> T1 | 60 -> 60 | 0 -> 0 | 4.42 -> 4.42 | 0.00 -> 0.00 |
| single | yes | 0 | none -> none | 60 -> 60 | 0 -> 0 | 4.39 -> 4.39 | 0.00 -> 0.00 |

## d194

- identical (except the run metadata: date, time, random ids): **no**
- moves before: {'G0': 12, 'G1': 6798, 'G2': 14, 'G3': 56}; after: {'G0': 12, 'G1': 6805, 'G2': 14, 'G3': 55}
- layers before/after: 100/100; tool changes before/after: 53/54
- preamble lines that differ:
```
@@ -2342,2 +2342,2 @@
-M140 S80 ; set bed temp
-M104 T0 S175 ; set temp
+M140 S60 ; set bed temp
+M104 T1 S170 ; set temp
@@ -2350 +2350,6 @@
-
+T0 S1 L0 D0
+
+
+
+
+; select tool that will be used to home & MBL
@@ -2353,6 +2358 @@
-
-
-; select tool that will be used to home & MBL
-T0 S1 L0 D0
-
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2365,2 +2365,2 @@
-M104 T0 S70 ; set idle temp
-M190 S80 ; wait for bed temp
+M104 T1 S70 ; set idle temp
+M190 S60 ; wait for bed temp
@@ -2370 +2370 @@
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2398,0 +2399,2 @@
+M591 S0 ; disable stuck detection
+
@@ -2400 +2402,29 @@
-; purge second tool
+; purge first tool
+;
+G1 F24000
+P0 S1 L2 D0; park the tool
+M109 T0 S250
+T0 S1 L0 D0; pick the tool
+G92 E0 ; reset extruder position
+
+G0 X30 Y-7 Z10 F24000 ; move close to the sheet's edge
+M104.1 T1 P12 Q12 S230
+G0 E30 X40 Z0.2 F170 ; purge while moving towards the sheet
+M104.1 T0 P48 Q49 S250
+G0 X70 E9 F800 ; continue purging and wipe the nozzle
+M73 Q1 S21
+G0 X73 Z0.05 F8000 ; wipe, move close to the bed
+M73 P1 R20
+G0 X76 Z0.2 F8000 ; wipe, move quickly away from the bed
+G1 E-20 F2400 ; retract
+
+G92 E0 ; reset extruder position
+
+M104 S70 T0
+
+
... 48 more
```
- layers that differ: 58 (0, 1, 4, 6, 7, 8, 10, 13, 15, 17, 20, 23, 24, 25, 26, 28, 29, 30, 32, 33, 34, 35, 37, 38, 40, 42, 45, 47, 50, 52, 54, 55, 56, 58, 60, 61, 62, 64, 65, 68 ...)

| layer | moves equal / changed / added / removed | tool order before -> after | same extrusion paths | same filament per role |
|---|---|---|---|---|
| 0 | 203 / 5 / 107 / 101 | T0 T1 -> T1 T0 | yes | yes |
| 1 | 129 / 12 / 0 / 0 | T1 -> T1 | yes | yes |
| 4 | 78 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 6 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 7 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 8 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 10 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 13 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 15 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 17 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 20 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 23 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 24 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 25 | 77 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 26 | 40 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 28 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 29 | 77 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 30 | 40 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 32 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 33 | 77 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 34 | 40 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 35 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 37 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 38 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 40 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 42 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 45 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 47 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 50 | 121 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 52 | 119 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 54 | 163 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 55 | 44 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 56 | 119 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 58 | 163 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 60 | 163 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 61 | 175 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 62 | 223 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 64 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 65 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 68 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 69 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 71 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 73 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 74 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 75 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 77 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 78 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 82 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 83 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 84 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 85 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 88 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 91 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 92 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 94 | 76 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 95 | 169 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 96 | 202 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 98 | 202 / 0 / 0 / 0 | T1 -> T1 | yes | yes |

- layer 0 filament per role and tool (mm): before: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T0 24.85, Solid infill T1 5.71, Support material T0 39.14
  after: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T1 24.85, Solid infill T1 5.71, Support material T0 39.14
- layer 1 filament per role and tool (mm): before: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.86
  after: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.86
- layer 4 filament per role and tool (mm): before: External perimeter T1 1.70, Internal infill T1 1.21, Perimeter T1 1.59, Support material T0 11.80
  after: External perimeter T1 1.70, Internal infill T1 1.21, Perimeter T1 1.59, Support material T0 11.80
- whole print, filament per role and tool (mm):
  - before: Bridge infill T1 98.75, External perimeter T1 198.65, Internal infill T1 282.23, Overhang perimeter T1 4.46, Perimeter T1 189.86, Skirt/Brim T0 24.85, Solid infill T1 228.60, Support material T0 276.83, Support material interface T0 176.93, Top solid infill T1 43.53
  - after: Bridge infill T1 98.75, External perimeter T1 198.65, Internal infill T1 282.23, Overhang perimeter T1 4.46, Perimeter T1 189.86, Skirt/Brim T1 24.85, Solid infill T1 228.60, Support material T0 276.83, Support material interface T0 176.93, Top solid infill T1 43.53

## d194m

- identical (except the run metadata: date, time, random ids): **no**
- moves before: {'G0': 12, 'G1': 6130, 'G2': 14, 'G3': 57}; after: {'G0': 12, 'G1': 6121, 'G2': 14, 'G3': 56}
- layers before/after: 80/80; tool changes before/after: 80/80
- preamble lines that differ:
```
@@ -2257,2 +2257,2 @@
-M140 S80 ; set bed temp
-M104 T0 S175 ; set temp
+M140 S60 ; set bed temp
+M104 T1 S170 ; set temp
@@ -2265 +2265,6 @@
-
+T0 S1 L0 D0
+
+
+
+
+; select tool that will be used to home & MBL
@@ -2268,6 +2273 @@
-
-
-; select tool that will be used to home & MBL
-T0 S1 L0 D0
-
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2280,2 +2280,2 @@
-M104 T0 S70 ; set idle temp
-M190 S80 ; wait for bed temp
+M104 T1 S70 ; set idle temp
+M190 S60 ; wait for bed temp
@@ -2285 +2285 @@
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2313,0 +2314,2 @@
+M591 S0 ; disable stuck detection
+
@@ -2315 +2317,29 @@
-; purge second tool
+; purge first tool
+;
+G1 F24000
+P0 S1 L2 D0; park the tool
+M109 T0 S250
+T0 S1 L0 D0; pick the tool
+G92 E0 ; reset extruder position
+
+G0 X30 Y-7 Z10 F24000 ; move close to the sheet's edge
+M104.1 T1 P12 Q12 S230
+M104.1 T0 P50 Q51 S250
+G0 E30 X40 Z0.2 F170 ; purge while moving towards the sheet
+G0 X70 E9 F800 ; continue purging and wipe the nozzle
+M73 P1 R18
+M73 Q1 S18
+G0 X73 Z0.05 F8000 ; wipe, move close to the bed
+G0 X76 Z0.2 F8000 ; wipe, move quickly away from the bed
+G1 E-20 F2400 ; retract
+
+G92 E0 ; reset extruder position
+
+M104 S70 T0
+
+
... 47 more
```
- layers that differ: 80 (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39 ...)

| layer | moves equal / changed / added / removed | tool order before -> after | same extrusion paths | same filament per role |
|---|---|---|---|---|
| 0 | 212 / 10 / 21 / 81 | T0 T1 -> T1 T0 | yes | yes |
| 1 | 116 / 29 / 80 / 47 | T1 T0 -> T0 T1 | no | yes |
| 2 | 141 / 30 / 21 / 21 | T0 T1 -> T1 T0 | no | yes |
| 3 | 15 / 7 / 27 / 21 | T1 T0 -> T0 T1 | yes | yes |
| 4 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 5 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 6 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 7 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 8 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 9 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 10 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 11 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 12 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 13 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 14 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 15 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 16 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 17 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 18 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 19 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 20 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 21 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 22 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 23 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 24 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 25 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 26 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 27 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 28 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 29 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 30 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 31 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 32 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 33 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 34 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 35 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 36 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 37 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 38 | 12 / 35 / 22 / 0 | T0 T1 -> T1 T0 | no | yes |
| 39 | 12 / 35 / 0 / 22 | T1 T0 -> T0 T1 | no | yes |
| 40 | 110 / 5 / 55 / 62 | T0 T1 -> T1 T0 | yes | yes |
| 41 | 135 / 3 / 43 / 38 | T1 T0 -> T0 T1 | yes | yes |
| 42 | 204 / 5 / 33 / 48 | T0 T1 -> T1 T0 | no | yes |
| 43 | 27 / 54 / 0 / 0 | T1 T0 -> T0 T1 | yes | yes |
| 44 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 45 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 46 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 47 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 48 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 49 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 50 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 51 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 52 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 53 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 54 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 55 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 56 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 57 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| 58 | 12 / 62 / 41 / 0 | T0 T1 -> T1 T0 | no | yes |
| 59 | 12 / 62 / 0 / 41 | T1 T0 -> T0 T1 | no | yes |
| ... | 20 more layers | | | |

- layer 0 filament per role and tool (mm): before: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T0 29.52, Solid infill T0 5.71
  after: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T1 29.52, Solid infill T0 5.71
- layer 1 filament per role and tool (mm): before: External perimeter T1 1.70, Perimeter T1 1.59, Skirt/Brim T1 4.68, Solid infill T0 6.86
  after: External perimeter T1 1.70, Perimeter T1 1.59, Skirt/Brim T0 4.68, Solid infill T0 6.86
- layer 2 filament per role and tool (mm): before: External perimeter T1 1.70, Perimeter T1 1.59, Skirt/Brim T0 4.68, Solid infill T0 6.88
  after: External perimeter T1 1.70, Perimeter T1 1.59, Skirt/Brim T1 4.68, Solid infill T0 6.88
- whole print, filament per role and tool (mm):
  - before: Bridge infill T0 98.75, External perimeter T1 198.65, Internal infill T0 282.23, Overhang perimeter T1 4.46, Perimeter T1 189.86, Skirt/Brim T0 34.20, Skirt/Brim T1 4.68, Solid infill T0 228.60, Top solid infill T0 43.53
  - after: Bridge infill T0 98.75, External perimeter T1 198.65, Internal infill T0 282.23, Overhang perimeter T1 4.46, Perimeter T1 189.86, Skirt/Brim T0 4.68, Skirt/Brim T1 34.20, Solid infill T0 228.60, Top solid infill T0 43.53

## d194n

- identical (except the run metadata: date, time, random ids): **yes**
- moves before: {'G0': 12, 'G1': 6777, 'G2': 14, 'G3': 4}; after: {'G0': 12, 'G1': 6777, 'G2': 14, 'G3': 4}
- layers before/after: 100/100; tool changes before/after: 53/53

## d194r

- identical (except the run metadata: date, time, random ids): **yes**
- moves before: {'G0': 12, 'G1': 6951, 'G2': 14, 'G3': 57}; after: {'G0': 12, 'G1': 6951, 'G2': 14, 'G3': 57}
- layers before/after: 100/100; tool changes before/after: 54/54

## d194s

- identical (except the run metadata: date, time, random ids): **no**
- moves before: {'G0': 12, 'G1': 6894, 'G2': 14, 'G3': 57}; after: {'G0': 12, 'G1': 6900, 'G2': 14, 'G3': 56}
- layers before/after: 100/100; tool changes before/after: 53/54
- preamble lines that differ:
```
@@ -2342,2 +2342,2 @@
-M140 S80 ; set bed temp
-M104 T0 S175 ; set temp
+M140 S60 ; set bed temp
+M104 T1 S170 ; set temp
@@ -2350 +2350,6 @@
-
+T0 S1 L0 D0
+
+
+
+
+; select tool that will be used to home & MBL
@@ -2353,6 +2358 @@
-
-
-; select tool that will be used to home & MBL
-T0 S1 L0 D0
-
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2365,2 +2365,2 @@
-M104 T0 S70 ; set idle temp
-M190 S80 ; wait for bed temp
+M104 T1 S70 ; set idle temp
+M190 S60 ; wait for bed temp
@@ -2370 +2370 @@
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2398,0 +2399,2 @@
+M591 S0 ; disable stuck detection
+
@@ -2400 +2402,30 @@
-; purge second tool
+; purge first tool
+;
+G1 F24000
+P0 S1 L2 D0; park the tool
+M109 T0 S250
+T0 S1 L0 D0; pick the tool
+G92 E0 ; reset extruder position
+
+G0 X30 Y-7 Z10 F24000 ; move close to the sheet's edge
+M104.1 T0 P63 Q63 S250
+M104.1 T1 P12 Q12 S230
+G0 E30 X40 Z0.2 F170 ; purge while moving towards the sheet
+G0 X70 E9 F800 ; continue purging and wipe the nozzle
+M73 P0 R20
+G0 X73 Z0.05 F8000 ; wipe, move close to the bed
+M73 P1 R20
+M73 Q1 S21
+G0 X76 Z0.2 F8000 ; wipe, move quickly away from the bed
+G1 E-20 F2400 ; retract
+
+G92 E0 ; reset extruder position
+
+M104 S70 T0
+
... 49 more
```
- layers that differ: 60 (0, 1, 4, 6, 10, 13, 15, 16, 19, 20, 22, 23, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 36, 37, 44, 46, 47, 49, 50, 51, 54, 55, 56, 58, 59, 60, 61, 62, 63, 64 ...)

| layer | moves equal / changed / added / removed | tool order before -> after | same extrusion paths | same filament per role |
|---|---|---|---|---|
| 0 | 263 / 149 / 0 / 133 | T0 T1 -> T1 T0 | no | yes |
| 1 | 129 / 12 / 0 / 0 | T1 -> T1 | yes | yes |
| 4 | 78 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 6 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 10 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 13 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 15 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 16 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 19 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 20 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 22 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 23 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 25 | 77 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 26 | 40 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 27 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 28 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 29 | 77 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 30 | 40 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 31 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 32 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 33 | 77 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 34 | 40 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 36 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 37 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 44 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 46 | 38 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 47 | 33 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 49 | 37 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 50 | 121 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 51 | 42 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 54 | 163 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 55 | 44 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 56 | 119 / 0 / 0 / 0 | T0 -> T0 | yes | yes |
| 58 | 163 / 0 / 0 / 0 | T1 T0 -> T1 T0 | yes | yes |
| 59 | 44 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 60 | 163 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 61 | 175 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 62 | 223 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 63 | 62 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 64 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 66 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 67 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 69 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 70 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 71 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 72 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 75 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 78 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 80 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 83 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 84 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 87 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 88 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 90 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 91 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 92 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 94 | 76 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 95 | 169 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 96 | 202 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 99 | 289 / 0 / 0 / 0 | T1 -> T1 | yes | yes |

- layer 0 filament per role and tool (mm): before: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T0 37.85, Skirt/Brim T1 6.34, Solid infill T1 5.71, Support material T0 39.14
  after: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T0 6.34, Skirt/Brim T1 37.85, Solid infill T1 5.71, Support material T0 39.14
- layer 1 filament per role and tool (mm): before: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.86
  after: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.86
- layer 4 filament per role and tool (mm): before: External perimeter T1 1.70, Internal infill T1 1.21, Perimeter T1 1.59, Support material T0 11.80
  after: External perimeter T1 1.70, Internal infill T1 1.21, Perimeter T1 1.59, Support material T0 11.80
- whole print, filament per role and tool (mm):
  - before: Bridge infill T1 98.75, External perimeter T1 198.65, Internal infill T1 282.23, Overhang perimeter T1 4.46, Perimeter T1 189.86, Skirt/Brim T0 37.85, Skirt/Brim T1 6.34, Solid infill T1 228.60, Support material T0 276.83, Support material interface T0 176.93, Top solid infill T1 43.53
  - after: Bridge infill T1 98.75, External perimeter T1 198.65, Internal infill T1 282.23, Overhang perimeter T1 4.46, Perimeter T1 189.86, Skirt/Brim T0 6.34, Skirt/Brim T1 37.85, Solid infill T1 228.60, Support material T0 276.83, Support material interface T0 176.93, Top solid infill T1 43.53

## d194seq

- identical (except the run metadata: date, time, random ids): **yes**
- moves before: {'G0': 12, 'G1': 6806, 'G2': 14, 'G3': 55}; after: {'G0': 12, 'G1': 6806, 'G2': 14, 'G3': 55}
- layers before/after: 100/100; tool changes before/after: 55/55

## d194w

- identical (except the run metadata: date, time, random ids): **no**
- moves before: {'G0': 12, 'G1': 9612, 'G2': 15, 'G3': 56}; after: {'G0': 12, 'G1': 9829, 'G2': 15, 'G3': 55}
- layers before/after: 80/80; tool changes before/after: 41/40
- preamble lines that differ:
```
@@ -2357,2 +2357,2 @@
-M140 S80 ; set bed temp
-M104 T0 S175 ; set temp
+M140 S60 ; set bed temp
+M104 T1 S170 ; set temp
@@ -2365 +2365,6 @@
-
+T0 S1 L0 D0
+
+
+
+
+; select tool that will be used to home & MBL
@@ -2368,6 +2373 @@
-
-
-; select tool that will be used to home & MBL
-T0 S1 L0 D0
-
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2380,2 +2380,2 @@
-M104 T0 S70 ; set idle temp
-M190 S80 ; wait for bed temp
+M104 T1 S70 ; set idle temp
+M190 S60 ; wait for bed temp
@@ -2385 +2385 @@
-M109 T0 S175 ; wait for temp
+M109 T1 S170 ; wait for temp
@@ -2413,0 +2414,2 @@
+M591 S0 ; disable stuck detection
+
@@ -2415 +2417 @@
-; purge second tool
+; purge first tool
@@ -2419,2 +2421,2 @@
-M109 T1 S230
-T1 S1 L0 D0; pick the tool
+M109 T0 S250
+T0 S1 L0 D0; pick the tool
@@ -2423,7 +2425,7 @@
-G0 X150 Y-7 Z10 F24000 ; move close to the sheet's edge
-M104.1 T0 P12 Q12 S250
-M104.1 T1 P74 Q75 S230
-G0 E30 X140 Z0.2 F170 ; purge while moving towards the sheet
-G0 X110 E9 F800 ; continue purging and wipe the nozzle
-G0 X107 Z0.05 F8000 ; wipe, move close to the bed
-G0 X104 Z0.2 F8000 ; wipe, move quickly away from the bed
+G0 X30 Y-7 Z10 F24000 ; move close to the sheet's edge
+M104.1 T1 P12 Q12 S230
+G0 E30 X40 Z0.2 F170 ; purge while moving towards the sheet
+M104.1 T0 P48 Q50 S250
+G0 X70 E9 F800 ; continue purging and wipe the nozzle
+G0 X73 Z0.05 F8000 ; wipe, move close to the bed
+G0 X76 Z0.2 F8000 ; wipe, move quickly away from the bed
@@ -2434 +2436,2 @@
-M104 S70 T1
+M104 S70 T0
... 26 more
```
- layers that differ: 79 (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39 ...)

| layer | moves equal / changed / added / removed | tool order before -> after | same extrusion paths | same filament per role |
|---|---|---|---|---|
| 0 | 203 / 176 / 0 / 182 | T0 T1 -> T1 T0 | no | no |
| 1 | 133 / 7 / 127 / 67 | T1 T0 -> T0 T1 | no | no |
| 2 | 128 / 6 / 72 / 120 | T0 T1 -> T1 T0 | no | no |
| 3 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 4 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 5 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 6 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 7 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 8 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 9 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 10 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 11 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 12 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 13 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 14 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 15 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 16 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 17 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 18 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 19 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 20 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 21 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 22 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 23 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 24 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 25 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 26 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 27 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 28 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 29 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 30 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 31 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 32 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 33 | 32 / 7 / 128 / 66 | T1 T0 -> T0 T1 | no | no |
| 34 | 32 / 6 / 71 / 120 | T0 T1 -> T1 T0 | no | no |
| 35 | 111 / 4 / 134 / 71 | T1 T0 -> T0 T1 | no | no |
| 36 | 111 / 3 / 76 / 125 | T0 T1 -> T1 T0 | no | no |
| 37 | 111 / 3 / 134 / 71 | T1 T0 -> T0 T1 | no | no |
| 38 | 111 / 3 / 76 / 125 | T0 T1 -> T1 T0 | no | no |
| 39 | 111 / 3 / 66 / 71 | T1 T0 -> T0 T1 | no | no |
| 40 | 200 / 6 / 0 / 29 | T1 -> T1 | no | no |
| 41 | 221 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 42 | 224 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 43 | 62 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 44 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 45 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 46 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 47 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 48 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 49 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 50 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 51 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 52 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 53 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 54 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 55 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 56 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 57 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 58 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| 59 | 58 / 0 / 0 / 0 | T1 -> T1 | yes | yes |
| ... | 19 more layers | | | |

- layer 0 filament per role and tool (mm): before: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T0 24.85, Solid infill T1 5.71, Support material T0 39.14, Wipe tower T0 4.16, Wipe tower T1 87.59
  after: External perimeter T1 1.84, Perimeter T1 1.70, Skirt/Brim T1 24.85, Solid infill T1 5.71, Support material T0 39.14, Wipe tower T0 89.73, Wipe tower T1 4.16
- layer 1 filament per role and tool (mm): before: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.86, Support material T0 8.20, Wipe tower T0 41.13, Wipe tower T1 4.16
  after: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.86, Support material T0 8.20, Wipe tower T0 4.16, Wipe tower T1 37.65
- layer 2 filament per role and tool (mm): before: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.88, Support material T0 8.20, Wipe tower T0 4.16, Wipe tower T1 37.65
  after: External perimeter T1 1.70, Perimeter T1 1.59, Solid infill T1 6.88, Support material T0 8.20, Wipe tower T0 41.13, Wipe tower T1 4.16
- whole print, filament per role and tool (mm):
  - before: Bridge infill T1 61.77, External perimeter T1 200.90, Internal infill T1 282.24, Perimeter T1 192.06, Skirt/Brim T0 24.85, Solid infill T1 265.96, Support material T0 317.95, Support material interface T0 128.19, Top solid infill T1 43.53, Wipe tower T0 525.24, Wipe tower T1 926.28
  - after: Bridge infill T1 61.77, External perimeter T1 200.90, Internal infill T1 282.24, Perimeter T1 192.06, Skirt/Brim T1 24.85, Solid infill T1 265.96, Support material T0 317.95, Support material interface T0 128.19, Top solid infill T1 43.53, Wipe tower T0 954.39, Wipe tower T1 834.53

## d194z

- identical (except the run metadata: date, time, random ids): **yes**
- moves before: {'G0': 7, 'G1': 6653, 'G2': 14, 'G3': 55}; after: {'G0': 7, 'G1': 6653, 'G2': 14, 'G3': 55}
- layers before/after: 100/100; tool changes before/after: 0/0

## single

- identical (except the run metadata: date, time, random ids): **yes**
- moves before: {'G0': 8, 'G1': 6179, 'G2': 14, 'G3': 50}; after: {'G0': 8, 'G1': 6179, 'G2': 14, 'G3': 50}
- layers before/after: 100/100; tool changes before/after: 0/0

