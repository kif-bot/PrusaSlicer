# #78 - Wipe tower extruder travels to the object without extruding there

Part of epic #2 (E02). Fixed by commit "Fix #13454: GCode: Do not travel to the object with the wipe tower extruder".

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
Configuration of this item: three tools, the objects are printed by T0 and T1, `wipe_tower_extruder` 3, i.e. T2 prints only the wipe tower.

## Result
- before: at 50 layer changes T2 travels from the wipe tower to the first point of the object (`G1 X18.961 Y18.961`) and back to the wipe tower for the tool change, without extruding on the object. The test reports "moves T2 off the wipe tower".
- after: T2 stays at the wipe tower; the travel to the object happens after the tool change, with the tool which prints there. The dashed travels in the plot are travels of T2 from the position of the previous tool to the wipe tower right after the tool change (the tool changer picks the tool where the old one ended), present before and after.

![layer change](layer-change.png)
![moves of T2](moves-of-t2.png)
