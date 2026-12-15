# #175 reporter project: base against head (numbers only)

The reporter project stays private; only counts and lengths are given here. Sliced with Arachne, arc fitting off,
ASCII G-code (`--perimeter-generator arachne --arc-fitting disabled --no-binary-gcode`), with `scripts/foldback.py`.

- **Base** (master `40fb171eca`): 11 fold-backs on 11 layers, longest 9.01 mm; 0 runs with only short spurs adding up to more than 1 mm (up to 0.00 mm)
- **Head** (`53d87e5ba5`): 0 fold-backs on 0 layers, longest 0.00 mm; 0 runs with only short spurs adding up to more than 1 mm (up to 0.00 mm)
- Layers: 167 in both. Layers with any change outside the volatile lines: 95; without the `M73` progress lines: 13.

| layer z (mm) | fold-back on base (mm) | fold-back on head (mm) | extruded on base (mm of filament) | extruded on head |
|---|---|---|---|---|
| 3.0 | 8.59 | 0.00 | 8.33315 | 8.01353 |
| 10.2 | 8.62 | 0.00 | 7.91783 | 7.59371 |
| 10.6 | 8.62 | 0.00 | 7.90318 | 7.57745 |
| 11.0 | 8.63 | 0.00 | 7.87641 | 7.55098 |
| 11.4 | 8.63 | 0.00 | 7.83805 | 7.51294 |
| 12.0 | 8.64 | 0.00 | 7.78745 | 7.46147 |
| 12.4 | 8.64 | 0.00 | 7.75988 | 7.43360 |
| 13.0 | 8.65 | 0.00 | 7.71588 | 7.38992 |
| 22.6 | 8.84 | 0.00 | 6.85908 | 6.52526 |
| 25.8 | 8.98 | 0.00 | 6.49695 | 6.16287 |
| 26.0 | 0.00 | 0.00 | 6.13339 | 6.13339 |
| 26.2 | 9.01 | 0.00 | 6.44670 | 6.10614 |
| 33.4 | 0.00 | 0.00 | 5.00541 | 5.00541 |
