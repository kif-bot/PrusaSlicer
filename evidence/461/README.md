# Evidence for #461: line context side-band (E06 step 1)

Base: fork master 415eddc52e. Head: the PR branch after the round 2 review fixes (1fddab7f6e).
Release build, Linux.

| File | Content |
|---|---|
| `before.txt` | Base: the context API does not exist; the new test does not compile against the base tree, no `[LineContext]` tests exist. |
| `after.txt` | Head: `libpgcode-tests` and `fff_print_tests` `[LineContext]` results, full ctest (16/16 suites, including the new `libpgcode-tests`). |
| `byte-identity-base-vs-head.txt` | The corpus exported by the base and by the head (markers enabled, stripped by the output stream), compared byte for byte: all eleven jobs identical, with the full SHA-256 of each normalized export. |
| `test_line_context_export.cpp` | The export-only harness built into `fff_print_tests` of the base commit (the corpus and the export helpers of the head test, no new API). |
| `compare-corpus.sh` | The comparison producing `byte-identity-base-vs-head.txt` from the two dump directories. |
| `annotated-*.txt` | Excerpts of exported G-code with the per-line contexts, for illustration. |

Two byte-identity checks were run:

1. **Within the head build** (the required invariant test, `fff_print_tests` "Line context markers do not
   change the exported G-code"): each corpus job is exported with marker emission enabled and with the
   test-only switch `GCode::set_line_context_markers_enabled(false)`, and the texts are compared.
2. **Against the base commit**: the same corpus exported by an unmodified base build (an export-only copy
   of the test helpers, which uses no new API) and by the head build. The only masked lines are the
   export time and the `config_id` UUID, which is random per process; both are also different between
   two runs of the base.

Corpus:
- vase mode;
- pressure equalizer;
- cooling slowdown (consistent surface logic with a transition distance, which splits moves);
- arc fitting;
- multi-tool with wipe tower (one object with two parts on two extruders, filament start/end and tool
  change G-code);
- sequential print (two instances, between-objects G-code);
- multi-tool with wipe tower, escaped tool change G-code (the tool selection is on its own line only
  after the C-style unescaping of the wipe tower);
- multi-tool split island (one island, perimeters on extruder 1 and infill on extruder 2, no wipe
  tower, custom tool change G-code without a tool selection, so the writer selects the tool);
- `gcode_substitutions` (a plain pattern, two multi-line regular expressions, one of which spans the
  marker positions with `s` mode, and one across a retraction and the next line);
- object labels disabled with a substitution of the empty text (`\A\z`), a substitution expanding one
  line into two and one deleting a line of the start G-code;
- color change, pause and custom G-code (two instances).

To reproduce the base/head comparison:
1. Base: check out 415eddc52e, copy `test_line_context_export.cpp` to `tests/fff_print/`, add it to the
   sources of `fff_print_tests` in `tests/fff_print/CMakeLists.txt`, build `fff_print_tests` and run
   `LINE_CONTEXT_TEST_DUMP_DIR=<base dir> fff_print_tests "[LineContextExport]"`.
2. Head: build `fff_print_tests` and run
   `LINE_CONTEXT_TEST_DUMP_DIR=<head dir> fff_print_tests "Line context markers do not change the exported G-code"`.
3. `compare-corpus.sh <base dir> <head dir>`.

Annotation format of the excerpts: `[l<layer> z<z> r<role> k<kind> o<object> t<tool> s<source>
d<perimeter depth> n<perimeter ordinal> p<loop kind> i<island>]`, with the enum values as numbers
(`LineSource`: 0 Prologue, 1 Epilogue, 2 Generated, 3 StartGCode, 4 EndGCode, 5 BeforeLayerGCode,
6 LayerGCode, 7 ToolChangeGCode, 8 ColorChange, 9 Pause, 10 Template, 11 BetweenObjects, 12 WipeTower;
`MoveKind`: 0 Other, 1 Extrude, 2 Travel, 3 Retract, 4 Unretract, 5 Wipe, 6 ZHop; `LoopKind`: 0 None,
1 Contour, 2 Hole).

Round 1 review changes in the evidence:
- `annotated-multi-tool-toolchange.txt` (wipe tower) and `annotated-split-island-toolchange.txt` (no
  wipe tower): the lines before the tool selection (`;END_FILAMENT_MARK`, `;TOOLCHANGE_MARK`) carry the
  old tool, the selection (`T1` / `T0`) and the lines after it the new one. In the split island job the
  perimeters and the infill of the island share island 0.
- `annotated-substitutions-labels-disabled.txt`: the `; empty write` comments of empty writes, the
  start G-code after the deletion of its second line (the generated lines after it keep source 2), and
  the expanded before layer G-code line (both lines carry source 5, the next line source 2).

Round 2 review changes in the evidence:
- `annotated-wipe-tower-escaped-toolchange.txt`: the tool change G-code of the wipe tower written with
  escaped newlines (`;TOOLCHANGE_MARK\nT[next_extruder]\n;AFTER_SELECTION_MARK`). After the unescaping
  the `T1` line and the lines after it carry tool 1, `;TOOLCHANGE_MARK` the old tool 0. The writer's
  own `T1` follows, as on the base.
