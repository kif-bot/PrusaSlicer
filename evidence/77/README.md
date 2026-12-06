# #77 - Wipe tower XY moves at the retraction or de-retraction feed rate

Part of epic #2 (E02). Fixed by commit "Fix #15473: WipeTower: Travel at the travel speed after a feed rate change of other axes".

## Environment
- before: `master` at 415eddc52e (3.0.0-alpha15), Linux x86_64, Release build
- after: branch `epic/2-toolchange-motion-safety` at 0e4eab25df (PR for epic #2), same build configuration
- The G-code is produced by the `[ToolChangeMotion]` tests in `tests/fff_print/test_multi.cpp` (two 20 mm cubes printed by two tools, generated in the test; custom tool change G-code `T[next_extruder] ; TEST_TOOLCHANGE`, travel speed 250 mm/s, retraction 35 mm/s, de-retraction 25 mm/s). The before run uses the test file of the PR head with the master sources.

## How to reproduce
```sh
fff_print_tests "[ToolChangeMotion]"     # from the build directory of the commit under test
```
`before/tool-change-motion-tests.txt` and `after/tool-change-motion-tests.txt` are the transcripts of both runs (absolute paths of the build machine removed). The G-code excerpts in `before/` and `after/` are copied from the G-code the tests check.

## Result
- before: the first travel of a wipe tower block (`G1 X239.250 Y153.850`) has no F and runs at the F of the preceding de-retraction (`G1 E2 F1500`); the travel to the cooling moves (`G1 Y4.960`) runs at the last unloading feed rate (`F1620`). Same with multi-tool ramming. The checker reports "XY move at the feed rate of a retraction or a Z move".
- after: these travels carry the travel feed rate (`F15000`), resp. the feed rate of the ramming turns (`F7200`).

![single extruder MM without cooling moves](semm-no-cooling.png)
![single extruder MM with cooling moves](semm-cooling.png)
![multi-tool ramming](multi-tool-ramming.png)
