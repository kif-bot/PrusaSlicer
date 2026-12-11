# #147 merge-result

PR #849 head `c7b1fb2c91` merged locally with master `d7ba7a356f` (merge `3e1d5ee2a9`, not pushed). Master includes #833 (speed modifiers keep the walls of the object), which also changes `PrintObject.cpp`. Release build, 8 jobs.

- The reproducer "Top solid infill of a narrow cavity floor is not printed in mid-air": passes. With master's `LayerRegion.cpp`, `LayerRegion.hpp` and `PrintObject.cpp`, it fails (`reproducer-on-master.txt`).
- The guards "Top solid infill of a narrow top resting on the layer below is printed": pass.
- `[Shells]`, `[Perimeters]`, `[Fill]`, `[PrintObject]`: 43 test cases, 44696 assertions, all pass.
- Full ctest: 22 of 22 suites pass.
- The duck of the issue, sliced on the merge result and on master, with its own settings and with `partial` vertical shells, at 0 % and 15 % infill (`role-diff.txt`). The only change in each of the four files is `Top solid infill` −1.68 mm, on z 16.2 only (1.679 mm → 0). That is the mid-air patch of #147.
