# #205: int() and ceil() of layer_z (upstream `prusa3d/PrusaSlicer#8620`)

Before = fork master `330ddd5f00`, after = branch `epic/23-placeholder-int-tolerance`.

## Unit test
`slic3r-biz-parser-tests "[PlaceholderParser]"`, including the new test case
"int() and ceil() of a value equal to an integer return that integer":
- `before/unit-test.txt`: five sections of the new test fail (`int(1.9999999999999998)` is 1, `ceil(3.0000000000000004)` is 4, assigning 1.9999999999999998 to an integer variable gives 1).
- `after/unit-test.txt`: all tests pass.

## CLI
Prusa MK4 0.4, `0.20mm SPEED @MK4 0.4`, `Prusament PLA @MK4 0.4`, a 20 mm cube (generated), after-layer G-code
`; LZ {layer_z} I {int(layer_z)} C {ceil(layer_z)}`. The table lists the first 16 layers; a layer is marked wrong when
`int()` / `ceil()` differ from the integer part / ceiling of `layer_z` rounded to 6 decimals.
- before: `int(layer_z)` wrong on 12 of 99 layers (e.g. `LZ 2 I 1`), `ceil(layer_z)` wrong on 6 (e.g. `LZ 3 C 4`).
- after: 0 and 0.

2.9.7 gives the same 12 wrong `int(layer_z)` values on this model (it has no `ceil()`).

Round 2 (head `61454efea5`): the test case gains sections for `ceil()` of a negative value near an integer and for the 1e-8 tolerance boundary. `[PlaceholderParser]` on the head: all tests passed (226 assertions in 5 test cases).
- `before/unit-test-r2.txt`: the round 2 test case on the base commit: 7 sections fail (the five above plus `ceil()` of a negative value near an integer and the 5e-9 snapping case).
- `after/unit-test-r2.txt`: `[PlaceholderParser]` on the head `61454efea5`: all pass.

- `merge-result-ctest.txt`: head `61454efea5` merged with master `f8926ab4f7` (master has CMake changes since the base): full build and ctest, 22/22 passed.
