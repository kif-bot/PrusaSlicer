# #676 review round 5

Head `76597a922e`, two commits on top of `d9ce2a0e94`:

- `5112ca0970` "libseqarrange: Check a scheduled position plus its shift exactly"
- `76597a922e` "Sequential check and arrange: Report the object that no rotation fits"

## Before (`d9ce2a0e94`)

- `before/probe-d9ce2a0e94.txt` runs the public-interface probe in `probe.cpp`. The arrange on a
  plate at X 2080..2120 mm places the object origin at (1099.9, 49.2) mm. The check of that same
  schedule throws `ObjectOutOfRangeException` for id 1.
- `before/fff-new-sections-d9ce2a0e94.txt` runs the new FFF sections against the old code.
  - With rotations, the arrange names "bar", which a rotation made fit, instead of "wide".
  - The offset section passes there only through the unchecked conversion of an offset beyond
    coord_t.

## After (`76597a922e`)

- `after/probe.txt`: the same schedule is checked with no conflict.

| Log | Result |
|---|---|
| `after/libseqarrange-range.txt` | 3763 assertions passed |
| `after/libseqarrange.txt` | 29 test cases, 23736 assertions passed |
| `after/sequentialprint.txt` (`[SequentialPrint]`) | 18 test cases, 3267 assertions passed |
| `after/sequentialarrange.txt` (`[SequentialArrange]`, FFF) | 12 test cases, 110 assertions passed |
| `after/arrange-interactor.txt` (slic3r-shared `[SequentialArrange]`) | 17 test cases, 485 assertions passed |
| `after/boundary-sweep.txt` | first free step right/left/up/down = 530/651/370/729, as on base |
| `after/ctest.log` (full ctest, -j4) | 22 of 22 passed |
