# #676 review round 4

Head `d9ce2a0e94`, two commits on top of `3b5199e1d5`:

- `02cb27385c` "libseqarrange: Take the shift back from an arranged position in 64 bits"
- `d9ce2a0e94` "Sequential arrange: Name the object out of the coordinate range"

## Probe

`probe.cpp` uses only the public interface. It is appended to `seq_test_interface.cpp` and run
with `libseqarrange_tests '[probe709r4]' -s`.

**Finding 2.** A plate at X 2080..2120 mm. The object's level at the nozzle is centred at X 1000 mm
and its later level at X 1200 mm, so the object is moved by 1100 mm.
- `before/probe-3b5199e1d5.txt`: the arrange throws `ObjectOutOfRangeException` for id 1.
- `after/probe.txt`: the object origin is placed at X 1099.9 mm, and its first level spans
  X 2094.9..2104.9 mm, on the plate.

**Finding 5.** A polygon spanning coord_t goes through the check, with and without decimation.
- `before/probe-3b5199e1d5.txt`: `ObjectOutOfRangeException` for id 5 in both cases, because the
  bed-fit extents overflowed coord_t.
- `after/probe.txt`: `ObjectTooLargeException` in both cases.

## Tests on the new head

| Log | Result |
|---|---|
| `after/libseqarrange-range.txt` (the range test case, with the three new sections) | 3739 assertions passed |
| `after/libseqarrange.txt` | 29 test cases, 23712 assertions passed |
| `after/sequentialprint.txt` (`[SequentialPrint]`) | 18 test cases, 3260 assertions passed |
| `after/sequentialarrange.txt` (`[SequentialArrange]`, FFF) | 12 test cases, 110 assertions passed |
| `after/arrange-interactor.txt` (slic3r-shared `[SequentialArrange]`) | 17 test cases, 485 assertions passed |
| `after/boundary-sweep.txt` | first free step right/left/up/down = 530/651/370/729, as on base |
| `after/ctest.log` (full ctest, -j4) | 22 of 22 passed |
