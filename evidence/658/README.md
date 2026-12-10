# #658: a 2.x project of a printer without a PrusaSlicer 3.0 profile

A project or configuration of PrusaSlicer 2.x whose printer has no printer profile (vendor
template) in PrusaSlicer 3.0 stays refused (decision: option A), but with a clear, translatable
message that names the printer preset and its 2.x printer model or vendor, and gives the way out.

- Before: fork `master` `e6c120dae6` (the message comes from the loader, unchanged up to the
  current `master`).
- After: branch `epic/8-658-unknown-printer-message`, head `aa41c01268` (on `master` `71cfa586e8`).
- Release build, fresh data directory and home for every run.

## Projects (not committed, public upstream attachments)

| Project | From | Printer in the project |
| --- | --- | --- |
| `Avoid Crossing Perimeter Project.3mf` | [Avoid.Crossing.Perimeter.Project.zip](https://github.com/user-attachments/files/19041357/Avoid.Crossing.Perimeter.Project.zip), report `prusa3d/PrusaSlicer#14216` (fork #126) | preset `Ender Dev`, printer model `Ender Dev`, no vendor in the notes |
| `water_bottle.3mf` | [water_bottle.zip](https://github.com/prusa3d/PrusaSlicer/files/10957249/water_bottle.zip), report `prusa3d/PrusaSlicer#10042` (fork #130) | preset `Creality Ender-3 V2`, printer model `ENDER3V2`, `PRINTER_VENDOR_CREALITY` |

## Commands

```sh
slic3r-app-launcher --datadir <fresh> --export-gcode <project>.3mf --output out.gcode
# The way out of the command line: the geometry with a printer of PrusaSlicer 3.0. The water
# bottle is 250 mm tall, so a printer with room for it (the XL) is used for both projects.
slic3r-app-launcher --datadir <fresh> --printer-profile "Prusa XL 0.4" --print-profile 0.20mm \
  --material-profile "Prusament PLA @XL 0.4" --export-gcode <project>.3mf --output out.gcode
```

Transcripts: `before/` and `after/` (`*-plain.txt`: without profiles, `*-profiles.txt`: with the
full profiles, with a summary of the G-code). The CLI prints some unrelated numeric debug lines
to the standard output while slicing the water bottle (on both revisions); they are left out.

## Result

| Project | Before (exit 1) | After (exit 1) |
| --- | --- | --- |
| Avoid Crossing Perimeter | `Loading file failed: Cannot find compatible printer HW config` | `Loading file failed: The printer preset "Ender Dev" of PrusaSlicer 2.x is for the printer model "Ender Dev", for which PrusaSlicer 3.0 has no printer profile. To slice its objects with a printer of PrusaSlicer 3.0, load only its geometry: with File > Import > Import STL/3MF in the application, or in the command line by giving a printer, a print and a material profile (--printer-profile, --print-profile, --material-profile).` |
| water_bottle | `Loading file failed: Cannot find compatible printer HW config` | `Loading file failed: The printer preset "Creality Ender-3 V2" of PrusaSlicer 2.x is for the printer model "ENDER3V2" by CREALITY, for which PrusaSlicer 3.0 has no printer profile. To slice its objects ... (same way out)` |

With the full profiles both projects are sliced as geometry, before and after (exit 0): the Avoid
Crossing Perimeter project in 15 layers (1.32 g), the water bottle in 1250 layers (257.23 g). The way
out the message names works; the change is the message only.

## Tests

- `before/cli-tests.txt`: the new CLI tests on the base (with the test file of the branch): 3 of
  16 test cases of `[legacy_config]` fail, on the messages.
- After: `[legacy_config]` 16/16 test cases pass; `[preset][legacy]`, `[legacy_preset_import]`,
  `[legacy_import_dialog]` pass; the full ctest passes: 22/22 (head `aa41c01268`).
