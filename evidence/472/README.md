# #472 - Travel after a tool change ignores the travel lift

Found while working on epic #2 (E02). Fixed by commit "GCode: Lift the travel after a tool change".

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/2-toolchange-motion-safety` at 0e4eab25df (PR for epic #2), same build configuration
- The G-code is produced by the `[ToolChangeMotion]` tests in `tests/fff_print/test_multi.cpp` (two 20 mm cubes printed by two tools, generated in the test; custom tool change G-code `T[next_extruder] ; TEST_TOOLCHANGE`, travel speed 250 mm/s, retraction 35 mm/s, de-retraction 25 mm/s). The before run uses the test file of the PR head with the master sources.
- The standalone G-code viewer is not available in 3.0.0-alpha15 (the application says so on start), the plots are drawn from the G-code text by a script.

## How to reproduce
```sh
fff_print_tests "[ToolChangeMotion]"     # from the build directory of the commit under test
```
`before/tool-change-motion-tests.txt` and `after/tool-change-motion-tests.txt` are the transcripts of both runs (absolute paths of the build machine removed). The G-code excerpts in `before/` and `after/` are copied from the G-code the tests check.
The second panel of the plot uses the XL project attached to #79 (no wipe tower, `travel_ramping_lift`, `travel_max_lift` 1.5), sliced with the CLI of both builds; the project itself is not copied here.

## Result
- before: after the tool change the new tool travels to its first extrusion at the height of the layer, over the print (about 45 mm in the test, 232 mm in the XL project). The checker reports "travel after a tool change below the lift height".
- after: the new tool lifts by the configured travel lift (`G1 Z1.2` for `retract_lift` 0.6 at Z 0.6, `G1 Z1.9` for `travel_max_lift` 1.5 at Z 0.4), travels, and lowers to the layer height. With a wipe tower the lift happens right after the tool change, before the travel to the purge start.

![Z along the travel after the tool change](z-after-tool-change.png)
![no wipe tower](travel-lift.png)
![wipe tower](travel-lift-wipe-tower.png)
