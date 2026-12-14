| case | old head vs A1 | transitions | top | gcode z master / old / A1 | peak master / old / A1 |
|---|---|---|---|---|---|
| seq-xl2t-empty-noramp.gcode | identical | 1 | 20.0 | - / - / - | 20.3 / 20.3 / 20.3 |
| seq-xl2t-empty-ramp.gcode | identical | 1 | 20.0 | - / - / - | 21.5 / 21.5 / 21.5 |
| seq-xl2t-g92-noramp.gcode | transitions only (1 lines) | 1 | 20.0 | 20.0 / 20.0 / 20.3 | 20.3 / 20.3 / 20.3 |
| seq-xl2t-g92-ramp.gcode | OTHER: -M104.1 T1 P72 Q77 S225 | 1 | 20.0 | 20.0 / 20.0 / 21.5 | 21.5 / 21.5 / 21.5 |
| seq-xl2t-park-noramp.gcode | transitions only (1 lines) | 1 | 20.0 | 20.0 / 20.0 / 20.3 | 20.3 / 20.3 / 20.3 |
| seq-xl2t-park-ramp.gcode | OTHER: +M104.1 T1 P120 Q126 S225 | 1 | 20.0 | 20.0 / 20.0 / 21.5 | 21.5 / 21.5 / 21.5 |
