# #76 - Z is not emitted after a tool change

Part of epic #2 (E02). Fixed by commit "Fix #15047: CoolingBuffer: Keep the Z move restoring the layer height after a tool change".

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
- before: after the tool change the new tool extrudes without any Z move (no wipe tower), resp. the de-retraction at the wipe tower runs at the height the tool change left (with a wipe tower). The G-code generator did emit the Z move, the cooling buffer removed it as a zero length move. The checker reports "extrusion at an unknown Z".
- after: `G1 Z.2` restores the layer height before the first extrusion of the new tool.

![no wipe tower](no-wipe-tower.png)
![wipe tower](wipe-tower.png)
