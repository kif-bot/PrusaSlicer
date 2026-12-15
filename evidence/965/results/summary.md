| case | arguments | master | fix | 2.9.7 |
|---|---|---|---|---|
| a | MK3S, `--no-binary-gcode --output-filename-format job.bgcode -o a.gcode` | binary `a.gcode` | ASCII `a.gcode` | ASCII `a.gcode` |
| a_dir | MK3S, `--no-binary-gcode --output-filename-format job.bgcode -o <dir>` | binary `job.bgcode` | ASCII `job.gcode` | ASCII `job.gcode` |
| b1 | project saved with `binary_gcode` off and the name format `{input_filename_base}.bgcode`, `-o <dir>` | binary `cube.bgcode` | ASCII `cube.gcode` | ASCII `cube.gcode` |
| b2 | the same project with `--no-binary-gcode`, `-o <dir>` | binary `cube.bgcode` | ASCII `cube.gcode` | ASCII `cube.gcode` |
| c | MK3S, `--binary-gcode --output-filename-format job.gcode -o <dir>` | ASCII `job.gcode` | ASCII `job.gcode` | binary `job.bgcode` |
| q2 | MK3S, `--no-binary-gcode --output-filename-format job.gcode -o x.bgcode` | ASCII `x.bgcode` | exit 1, no file | ASCII `x.bgcode` |
| q2_upper | MK3S stock profiles, `-o x.BGCODE` | ASCII `x.BGCODE` | exit 1, no file | ASCII `x.BGCODE` |
| on_o_bg | MK3S, `--binary-gcode --output-filename-format job.gcode -o x.bgcode` | ASCII `x.bgcode` | binary `x.bgcode` | binary `x.bgcode` |
| on_o_g | MK3S, `--binary-gcode --output-filename-format job.bgcode -o x.gcode` | binary `x.gcode` | ASCII `x.gcode` | binary `x.gcode` |
| mk3s_stock | MK3S stock profiles (`binary_gcode` off), `-o <dir>` | ASCII `cube_0.2mm_PLA_MK3S_25m.gcode` | ASCII `cube_0.2mm_PLA_MK3S_25m.gcode` | ASCII `cube_0.2mm_PLA_MK3S_25m.gcode` |
| mk4s_stock | MK4S stock profiles (`binary_gcode` on), `-o <dir>` | not run | ASCII `cube_0.2mm_PLA_MK4S_13m.gcode` | binary `cube_0.4n_0.2mm_PLA_MK4S_13m.bgcode` |
