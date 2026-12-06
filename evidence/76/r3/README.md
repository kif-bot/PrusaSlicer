# #76 - review round 3 of epic #2 (E02): one recognizer of the G-code commands in the cooling buffer

Review round 2 of the epic #2 PR (blocking 2): the cooling buffer classified the moves by the untrimmed line and
tracked the position on the trimmed one. The filament start G-code `G1 Z0.2 F15000` / `G91` / ` G1 Z0.2 F15000` /
`G90` (the second move indented) raised Z to 0.4 without the cooling buffer noticing, it removed the generated
`G1 Z.2` restoring the layer height as redundant and the new tool extruded at Z0.4. The same with a tab after the
command or `G01`.

Fixed by commit "CoolingBuffer: Recognize the G-code commands by one parser": one parser recognizes the command of a
line (leading whitespace, a line number, lower case letters, parameters with or without spaces) for the move
classification, the position tracking, the dwell time, the commands moving the print head and the feed rate the
cooling buffer rewrites.

## Environment
- before: branch `epic/2-toolchange-motion-safety` at 0fff59212a (the reviewed PR head), Linux x86_64, Release build
- after: the same branch at 27229c0535 (the PR head after round 3), same build configuration
- The before run uses the test files of the new PR head with the sources of 0fff59212a, see `../../472/r3/README.md`.

## How to reproduce
```sh
fff_print_tests "[Cooling]"
fff_print_tests "[ToolChangeMotion]"
```

## Result
- `before/cooling-tests.txt`: the new test case fails 7 times, for the indented, tab separated and `G01` relative Z
  moves and the feed rate changes in these formats. `after/cooling-tests.txt`: `All tests passed`.
- `filament-start-gcode.gcode.txt` (the reviewed snippet as the filament start G-code of a tool changer, no wipe tower,
  no lift): before, after the second tool change the travel goes to the object without a Z move and the tool extrudes
  at Z0.4. After, `G1 Z.2` precedes the travel. The cooling buffer also drops the repeated `F15000` of the indented
  custom move now, as it does for a move written without indentation.
- In `../../472/r3/after/tool-change-motion-tests.txt`, the test "an indented relative move after a known Z" and all
  configurations with custom G-code with relative moves pass.
