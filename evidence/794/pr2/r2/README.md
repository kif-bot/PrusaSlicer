# #794 PR 2, review round 1 fixes (#846)

Head `30f17e076c` (`epic/23-physical-printer-placeholder-gcode`), stacked on #842 (`14e2471d4b`). Release build,
Linux. One job: head build, new and affected tests, full ctest, then two red builds of the same tree.

#842's `PrintApply.cpp` no longer builds with this head (`Print::apply()` has a new parameter), so the red
builds change only the lines in question:
- **before**: the head without the three lines of `init_placeholder_parser()` that define
  `physical_printer_settings_id` and `physical_printer_preset`; that is what #842 lacks.
- **before-r1**: the head with the round 1 behaviour, the physical printer name always counts
  (`if (reads_physical_printer)` forced in `preset_names_differ()`, and the gating in
  `SlicingInteractor::refresh_physical_printer_name()` removed).

| | before | before-r1 | after (head) |
|---|---|---|---|
| `[PresetPlaceholders]` | fail, "Invalid data" | | pass |
| `[ResultExport]` | fail, error 40 `PlaceholderParser` | | pass |
| CLI "CLI fills the preset name placeholders of the custom G-code" | fail, "Placeholder parser substitution failed" | | pass |
| "Each config container gets the physical printer name of its own printer" (new) | pass (it checks the names and the re-push, not the G-code) | | pass |
| "Another physical printer keeps the G-code which does not use its name" (new) | | fail in both sections: `Modified == Finished` | pass |

- Affected suites on the head: `slic3r-shared-tests "[slicing],[PhysicalPrinter],[ProjectInteractor],[ResultExport]"`,
  862 assertions in 86 test cases passed (`after/affected-suites-summary.txt`).
- Full ctest on the head: 22/22 suites passed (`after/ctest-summary.txt`).
