# #741: first-layer closing distance kept from the first object sliced

Commit under test: `b72d6934ec` (branch `epic/741-closing-radius`, based on master `01f85b6718`).

The test "PrintObject: The first layer of an object with several regions is closed with its own slice
closing radius" (`tests/fff_print/test_printobject.cpp`) slices an object of two 10 × 10 × 2 mm boxes
0.75 mm apart, the second with its own `fill_density` (two regions), with elephant foot compensation
0.2 mm, three times in one process with `slice_closing_radius` 0.049, 0.3 and 0.049 mm. It counts the
islands of the first layer: expected 2, 1, 2.

| Build | Runs | Result |
|---|---|---|
| master `PrintObjectSlice.cpp` + the new test | 3 | fails 3/3: the 0.3 mm slicing gives 2 islands (the static kept 0.049 mm) — `test-master.txt` |
| fix | 3 | passes 3/3 (9 assertions) — `test-head.txt` |
| fix, full ctest | 1 | 22/22 — `ctest-head.txt` |

Both builds are the same tree; only `PrintObjectSlice.cpp` was swapped between them.

No corpus G-code diff: a process that slices with one radius computes the same distance as before.
Only a later slicing with another radius in the same process changes, to what a fresh process gives.
