# #75 - review round 1 of PR #455: empty value per tool, missing preset collections

Findings 1 and 4 of the review of PR #455. Fixed by commits "Presets: Keep the default of an empty value per tool", "Presets: Apply the empty extruder offset to an evaluated printer" (test) and "Presets: Offer no print of a bundle without tool print or material presets".

## Environment
- before: branch `epic/1-config-panic-errors` at 60372f2c36 (the PR head reviewed in round 1) with only the new tests of round 2 applied, Linux x86_64, Release build
- after: branch `epic/1-config-panic-errors` at 43c1fefdfd, same build configuration
- `build/` is the Release build directory, `build-assertions/` a Release build with `-D_GLIBCXX_ASSERTIONS` (libstdc++ bounds checks), used where an out-of-bounds read is not observable in Release.
- Transcripts are shortened (`[...]`, stack traces); the commands, the messages and the exit codes are unchanged.

## How to reproduce
```sh
cd <build dir>/src/slic3r-shared
reproducer/run-tests.sh ./slic3r-shared-tests <output dir>    # runs every reproducer of round 2 separately
```

## Result
- "Preset Evaluator keeps the default of an empty extruder offset of a profile": a printer profile with `extruder_offset: []` (read by the YAML loader as an empty `Bools`). before: SIGFPE (exit code 136) in the tool parity of the preset evaluator, the modulo of the repeated values by the size zero. after: the item keeps its default, the printer and its print presets are offered.
- "Preset Evaluator offers no print of a bundle without some kind of presets": the test profiles without the tool print presets, or without the material presets. before: the release assertion that every collection exists fires. Inside the evaluator the assertion handler turns it into an exception, so the test sees an exception; in the application the callers of `evaluate()` catch it, so the printer and all its presets disappear. after: the printer is evaluated, no print preset is offered.
- "Loading an empty extruder offset reports an issue" / "Loaded extruder offset has a value per tool": a project configuration with an empty, shorter or longer extruder offset. before: the empty value is loaded without an issue and other sizes are kept, which `SquashedConfig` later asserts. after: the empty value is reported and the default kept, other sizes are fitted to the tool count.

![Tests before/after](tests-before-after.png)
