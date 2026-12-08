# #102 (engine): import of 2.x physical printers, location of 2.x data directories (E08 slice S3c)

Head: `b014a730e3ffd853f4def6b2a9509748ce8d951b` (PR #664, after review round 1), on master `d927ac68dd` (S3b, #622, merged).

Before (master, `evidence/102-s3b/`): physical printers of a 2.x data directory or config bundle were
skipped, and nothing located the 2.x data directory.

After:
- `import-report.txt`: the report of the import of the fixture data directory
  `src/slic3r-shared/test/data/legacy_2_9_7_datadir/` into the 3.0 presets of the head. "My MK3S Link"
  (PrusaLink with an API key) is imported with the HW config of the imported "My MK3S", and its print
  host line shows the key as "(set)". "My Ender-3 OctoPi" is skipped: none of its printers can be
  created in 3.0 (owner decision Q5).
- `written-files.txt`: the written `printer_configs.json`, user presets and the physical printer JSON
  (secrets replaced by "(set)" and the file name uuid by `<uuid>` for this file). Its HW config has the
  `config_id` of the entry in `printer_configs.json`.
- `stock-names.txt`: a config bundle of 2.x has no system printers, so a physical printer of a stock
  printer names it only by its 2.x name. The names generated from the 3.0 vendor data with the 2.9.7
  naming convention match 198 of the 219 printer section names of the public 2.9.7 `PrusaResearch.ini`
  and `PrusaResearchSLA.ini` (`MATCHED`). The 21 misses (`MISS`) are MMU1/MMU2 printers and Single MMU
  nozzles that 3.0 has no hardware for. `EXTRA` lists generated names 2.9 never wrote (printers new in
  3.0); the match is exact, so they cannot claim another printer. Inputs: `inputs/StockNamesCorpus.inc`
  and `inputs/printer_sections_2_9_7.ini` (the section names, from the public 2.9.7 release).
- `inputs/EvidenceTest.inc`: the hidden Catch2 case appended to `LegacyPresetImporterTests.cpp` for this
  run, not part of the PR.

`legacy_datadir_candidates()` is covered by `DirectoriesTests.cpp` (XDG, `~/.config`, Flatpak, beta and
alpha, a directory without presets); it is not used by the application until slice S4.

Tests on the head: `[legacy_preset_import]` 59 cases (1036 assertions), `[config]`, `[legacy_import]`,
`[preset]`, `[PhysicalPrinterStorage]`, `[HwConfigMutation]`, the CLI `[legacy_config]` cases and the
`slic3r-base` tests pass; the whole `ctest` run on the head is recorded in the PR.
