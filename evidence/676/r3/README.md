# #676 review round 3

Head `3b5199e1d5` ("libseqarrange: Keep the shift of an object out of the range in 64 bits"), on
top of `f9584ff4bf`.

## Probe: an object close to an end of coord_t

`probe.cpp` uses only the public interface, so the same test case runs on both heads (appended to
`seq_test_interface.cpp`, run as `libseqarrange_tests '[probe709r3]' -s`). It takes a strip
0.05 mm wide and 10 mm tall at x 2147.43..2147.48 mm, plus its mirror at the negative end. The
centre of each strip rounds to ±2147.5 mm, which is beyond coord_t. Each strip is compared with
its mesh translated by that exact shift, at the same physical placement.

- `before/probe-f9584ff4bf.txt`:
  - **Positive end:** the check and the arrange report `ObjectOutOfRangeException` although the
    translated mesh is checked (2 conflicts, 2 clear) and placed at a position that fits coord_t
    when moved back.
  - **Negative end:** the arrange returns x = -2027567296, which is off the bed by 2^32 units
    (the wrapped shift). It should report the range instead.
- `after/probe.txt`:
  - **Both ends:** the check gives the verdicts of the translated mesh.
  - **Positive end:** the arrange places the object at the reference x minus 2147500000
    (-2027600000).
  - **Negative end:** the arrange reports `ObjectOutOfRangeException` for id 1, because the
    position on the plate moved back leaves coord_t.

## Tests on the new head

| Log | Result |
|---|---|
| `after/libseqarrange-range.txt` (the range test case, with the new both-ends section) | 3709 assertions passed |
| `after/libseqarrange.txt` | 29 test cases, 23682 assertions passed |
| `after/sequentialprint.txt` (`[SequentialPrint]`) | 18 test cases, 3262 assertions passed |
| `after/sequentialarrange.txt` (`[SequentialArrange]`) | 12 test cases, 110 assertions passed |
| `after/boundary-sweep.txt` | first free step right/left/up/down = 530/651/370/729, as on base |
| `after/ctest.log` (full ctest, -j4) | 22 of 22 passed |
