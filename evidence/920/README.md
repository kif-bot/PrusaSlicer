# #920 evidence: a number which an int or bool item cannot hold is rejected and shown

Head `42afeab081` (branch `epic/24-920-reject-fractional-int`, review round 1, merged with master
`3eb457e631`). Built and tested on this head, Release, `ctest -j4`.

Round 1 replaced `after/`, `cli/`, `gui/` and `tools/`; `before/` is unchanged (the tests of the
first commit against the master evaluator). The tests of round 1 use functions added in round 1, so
they have no run on the earlier head.

## Before and after: unit tests

- `before/preset-tests.log`: master evaluator (`edacd1929c`) with the tests of the first commit,
  `slic3r-shared-tests "[preset]"`. **3 test cases fail, 48 assertions**:
  - int `solid_infill_every_layers` `2.7`, `1e12`, `-3e9`, `nan`, `inf` and
    `standby_temperature_delta` `-0.5`, bool `thin_walls` `0.5` and `2`: the item is not its default
    and no error is logged (the value was cast);
  - optional int `idle_temperature: '150.5'`: the CORE One materials have 150 (truncated);
  - SLA `tilt_down_cycles: [2.0, 2.5]` and `use_tilt: [0.0, 0.5]`: cast element by element.
- `after/preset-tests.log`: head, **all 78 test cases pass (6036 assertions)**.
- `after/shipped-profiles-test.log`: "Preset Evaluator finds no value issue in the profiles of the
  application": the FFF and SLA bundles of `resources/presets`, a printer configuration of each
  printer template (as at the first start); **no issue, 1.1 s**.
- `after/ctest.log`: full suite with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`, **22/22 passed**.

## CLI

A user print preset `cli/print-920 bad values.yaml` (based on `0.20mm SPEED @COREONE 0.4HF`, with
`solid_infill_every_layers: 2.7`, `thin_walls: 0.5` and `arc_fitting: emit_from_a_newer_profile`) in
a throwaway `--datadir`, then:

```
prusa-slicer --datadir <dir> -g --printer-profile "Prusa CORE One & One+ 0.4 HF" \
  --print-profile "920 bad values" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" \
  -o bad.gcode cube.stl
```

- `cli/cli-bad.stderr`: at the default log level, one line per bad value, naming the item, the value
  and the preset. Each line is printed once, although two printer configurations evaluate the
  preset. The unknown enum value line also lists the accepted values:
  `Invalid value of item arc_fitting: unknown value 'emit_from_a_newer_profile', accepted values are: disabled, emit_center (preset '920 bad values')`.
- `cli/bad-gcode-values.txt`: the G-code has the definition defaults, `arc_fitting = disabled`,
  `solid_infill_every_layers = 0` and `thin_walls = 1` (the default of `thin_walls` is true; the
  system preset sets 0. This is the definition-default caveat of the PR).
- `cli/cli-bad.exit`: exit 0, unchanged. A non-zero exit for a used preset is follow-up #947.

Clean start guard: the same command with the shipped `0.20mm SPEED @COREONE 0.4HF` and a fresh data
dir, `cli/cli-clean.stderr`, prints no `Invalid value of item` or `Type mismatched` line (the two bed
model lines are printed on master too: the throwaway data dir has no bed model). Exit 0.

## Desktop app

The app started headless (Xvfb, in-app test server) with a fresh profile; the welcome dialog of the
first start was skipped by marking the profile initialized. The user preset above was added before
the second start.

- `gui/bad-start.png`: the warning notification at start, "Some values of the presets cannot be
  used. These settings have their built-in default, not the value of the parent preset:", then one
  line per item and message, sorted: `arc_fitting: unknown value 'emit_from_a_newer_profile' (920 bad values)`,
  `solid_infill_every_layers: 2.7 is not a whole number (920 bad values)` and
  `thin_walls: 0.5 is not a boolean value, use true or false (920 bad values)`. The enum line has no
  list of accepted values. The notification scrolls; `gui/bad.log` has its full text, read from the
  UI tree, `gui/bad-app-errors.log` the log lines.
- Clean start guard: `gui/clean-start.png`, the same start without the user preset: **no
  notification**, and no `Invalid value of item` or `Type mismatched` line in the app log
  (`gui/clean.log`, `gui/clean-app-errors.txt`).

## Tools

`tools/ev.sh` (CLI runs and the GUI runs) and `tools/gui.py` (drives the app through its test
server). Run from the source root inside the build environment, with the build in `build`.
