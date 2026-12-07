# #102 (engine): import of 2.x user presets that inherit a system preset (E08 slice S3a)

Head: `8733b9e4985d1e2df9e8755603e0ac0b377c9942` (PR #604), on master `b7a9c25f56`.

Before: PrusaSlicer 3.0 has no import of 2.x presets: no function reads a 2.x data directory or config
bundle (the new API does not exist on master, so the tests of the PR do not compile there).

After:
- `import-report.txt`: the report of the import of the fixture data directory
  `src/slic3r-shared/test/data/legacy_2_9_7_datadir/` (2.9.7 INI format) into the 3.0 presets of the head:
  three presets imported, an Ender print (no 3.0 counterpart), a print without a parent and a printer
  skipped with the reason.
- `written-presets.yaml.txt`: the user preset files written: each inherits its 3.0 system preset
  unconditionally, applies where it applies (condition) and stores only the values the 2.x preset sets.
- `corpus.txt`: every 2.9.7 system print, filament, SLA print and SLA material preset of the public
  2.9.7 release as the parent of a user preset: print 141 of 519, filament 210 of 5761, SLA print 6 of 6,
  SLA material 0 of 478 resolve by name; the others are reported as skipped (3.0 renamed the presets of
  the older printers, e.g. "0.15mm QUALITY @MK3" is "0.15mm QUALITY @MK3 0.4"). Resolving those through
  the 2.x compatibility and the printers of the import is slice S3b.
- `inputs/`: `make_corpus.py` (writes the corpus bundle from the 2.9.7 profiles) and `CorpusTest.inc`
  (two hidden Catch2 cases appended to `LegacyPresetImporterTests.cpp` for these runs, not part of the PR).

Tests on the head: `[legacy_preset_import]` 12 cases (217 assertions), and the whole `ctest` (19 test
executables) pass.
