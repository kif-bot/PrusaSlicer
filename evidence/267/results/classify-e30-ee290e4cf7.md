| case | result | layers | differing layers: moved travel / feedrate / M73 only | moved travels | in the next object's block | lines they moved behind | unexplained layers |
|---|---|---|---|---|---|---|---|
| seq_coreone_profile | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| seq_firmware_noramp_nowipe | identical | 75 | | | | | |
| seq_firmware_noramp_wipe | identical | 75 | | | | | |
| seq_firmware_ramp_nowipe | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| seq_firmware_ramp_wipe | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| seq_mk4_profile | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216, 'M74': 72, 'M104': 3} | 0 |
| seq_octoprint_noramp_nowipe | identical | 75 | | | | | |
| seq_octoprint_noramp_wipe | identical | 75 | | | | | |
| seq_octoprint_ramp_nowipe | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| seq_octoprint_ramp_wipe | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| seqbrim_firmware | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| seqbrim_octoprint | explained | 75 | 72 / 0 / 0 | 72 | 72/72 | {'comment': 216} | 0 |
| sim_coreone_profile | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| sim_firmware_noramp_nowipe | identical | 25 | | | | | |
| sim_firmware_noramp_wipe | identical | 25 | | | | | |
| sim_firmware_ramp_nowipe | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| sim_firmware_ramp_wipe | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| sim_mk4_profile | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'M74': 24, 'M104': 1, 'label': 48} | 0 |
| sim_octoprint_noramp_nowipe | identical | 25 | | | | | |
| sim_octoprint_noramp_wipe | identical | 25 | | | | | |
| sim_octoprint_ramp_nowipe | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| sim_octoprint_ramp_wipe | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| simbrim_firmware | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| simbrim_octoprint | explained | 25 | 24 / 0 / 0 | 24 | 24/24 | {'comment': 72, 'label': 48} | 0 |
| simlayergcode_firmware_noramp | identical | 25 | | | | | |
| simlayergcode_firmware_ramp | explained | 25 | 24 / 24 / 1 | 24 | 24/24 | {'motion': 24, 'label': 48}; motion lines: `G1 X10 Y200 ; E30_LAYER_GCODE_PARK` x24 | 0 |

Totals: ... inside its block: 792, explained: 17, identical: 9, moved travels before an extrusion outside every block: 0, moved travels into an object: 792
