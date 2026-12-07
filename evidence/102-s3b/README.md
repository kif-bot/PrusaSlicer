# #102 (engine): import of 2.x printers and of presets whose parent 3.0 renamed (E08 slice S3b)

Head: `1d5fa08754a5886c0c2c25aa3f999ca17fcd0394` (PR #622, after review round 4), on master `8315820ba0` (S3a, #604, merged).

Before (master, `evidence/102/`): only presets whose parent 3.0 offers under the same name were imported
(print 141 of 519, filament 9 of 5761, SLA print 6 of 6, SLA material 0 of 478 of the 2.9.7 system
presets as parents), and printers were not imported.

After:
- `import-report.txt`: the report of the import of the fixture data directory
  `src/slic3r-shared/test/data/legacy_2_9_7_datadir/` (2.9.7 INI format, with a subset of the 2.9.7
  vendor profiles) into the 3.0 presets of the head: printers imported with their HW configs, an Ender-3
  and a printer with a nozzle 3.0 lacks skipped with the presets that applied only to them, and
  presets resolved by the same name, by the name without the printer suffix, or to the printer's
  default preset, each with the parent it got.
- `written-files.txt`: the `printer_configs.json` and the user preset files written by the commit.
- `corpus.txt`: every 2.9.7 system printer of the public 2.9.7 release as a user printer and every
  2.9.7 print, filament, SLA print and SLA material as a child, with the 35 vendor profiles:

  | Kind | Same name | Short name | Default | Skipped |
  |---|---|---|---|---|
  | print | 141 | 192 | 180 | 6 |
  | filament | 9 | 4900 | 813 | 39 |
  | SLA print | 6 | 0 | 0 | 0 |
  | SLA material | 0 | 406 | 72 | 0 |

  Printers: 198 imported, 868 skipped (models or nozzles 3.0 has no template for). No condition errors.
- `inputs/`: `make_corpus.py` (writes the corpus bundle from the 2.9.7 profiles) and `CorpusTest.inc`
  (hidden Catch2 cases appended to `LegacyPresetImporterTests.cpp` for these runs, not part of the PR).

Tests on the head: `[legacy_preset_import]` 48 cases (792 assertions), `[config]`, `[legacy_import]`,
`[preset]` and the CLI `[legacy_config]` cases pass. The whole `ctest` (20 test executables) passed on
the previous head `662b9ffcc0`, which differs only in the handling of user presets named like system
presets and a reason text; the run on this head is recorded in the PR.
