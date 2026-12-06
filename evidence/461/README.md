# Evidence for #461: line context side-band (E06 step 1)

Base: fork master 415eddc52e. Head: the PR branch (commits "libpgcode: Add line contexts and G-code
section helpers" and "GCode: Emit line contexts of the generated G-code"). Release build, Linux.

| File | Content |
|---|---|
| `before.txt` | Base: the context API does not exist; the new test does not compile against the base tree, no `[LineContext]` tests exist. |
| `after.txt` | Head: `libpgcode-tests` and `fff_print_tests` `[LineContext]` results, full ctest (16/16 suites, including the new `libpgcode-tests`). |
| `byte-identity-base-vs-head.txt` | The corpus exported by the base and by the head (markers enabled, stripped by the output stream), compared byte for byte: all eight jobs identical. |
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
- cooling slowdown;
- arc fitting;
- multi-tool with wipe tower (one object with two parts on two extruders, filament start/end and tool
  change G-code);
- sequential print (two instances, between-objects G-code);
- `gcode_substitutions` (a plain pattern, two multi-line regular expressions, one of which spans the
  marker positions with `s` mode, and one across a retraction and a lift);
- color change, pause and custom G-code (two instances).

Annotation format of the excerpts: `[l<layer> z<z> r<role> k<kind> o<object> t<tool> s<source>
d<perimeter depth> n<perimeter ordinal> p<loop kind> i<island>]`, with the enum values as numbers
(`LineSource`: 0 Prologue, 1 Epilogue, 2 Generated, 3 StartGCode, 4 EndGCode, 5 BeforeLayerGCode,
6 LayerGCode, 7 ToolChangeGCode, 8 ColorChange, 9 Pause, 10 Template, 11 BetweenObjects, 12 WipeTower;
`MoveKind`: 0 Other, 1 Extrude, 2 Travel, 3 Retract, 4 Unretract, 5 Wipe, 6 ZHop; `LoopKind`: 0 None,
1 Contour, 2 Hole).
