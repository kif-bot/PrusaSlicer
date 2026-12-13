# Stress run: base vs new

- instances: base 1664, new 1664; missing in new: 0, missing in base: 0
- changed instances: 109 of 1664 (0.4 nozzle: 26, 0.8 nozzle: 83)
- changed by shape: L 3, T 7, blob 78, disc 1, frame 3, frame23 3, poly3 1, poly5 7, poly6 4, poly8 2
- nonpos: base 0, new 0
- degenerate: base 0, new 0
- out-and-back: base 0 instances (0.000 mm), new 0 instances (0.000 mm)
- dots: base 276, new 167
- narrowest junction over changed instances, nozzle 0.4: base 0.292, new 0.101 mm
- narrowest junction over changed instances, nozzle 0.8: base 0.580, new 0.208 mm
- largest pocket (more than 0.005 mm2 apart): worse in 0, better in 71
- pockets in total: worse in 3 (+0.069 mm2), better in 94 (-43.509 mm2); all: 218.582 -> 175.139 mm2
- new pockets where base had none: 0
  - blob33h nozzle 0.8 perimeters 3: largest 0.105 -> 0.105, total 0.255 -> 0.312 mm2, dots 0 -> 0, lines 6 -> 7
  - blob23h nozzle 0.8 perimeters 5: largest 0.373 -> 0.373, total 0.888 -> 0.894 mm2, dots 0 -> 0, lines 7 -> 8
  - blob23h nozzle 0.8 perimeters 8: largest 0.373 -> 0.373, total 0.888 -> 0.894 mm2, dots 0 -> 0, lines 7 -> 8
- changed instances: length x width 16769.3 -> 16918.7 mm2 (+0.89%) against an input area of 17300.9 mm2; overlap 1364.49 -> 1419.46 mm2
- largest flow/area ratio: base 1.0420, new 1.0452
