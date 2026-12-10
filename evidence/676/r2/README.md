# #676 review round 2 of PR #709: a moved object is the same object centred; no 32-bit wrap

Failures of the review of `4f9abdef3c`: (1) a moved object clears layouts that the centred one
flags; (2) the arrange wraps a far instance offset. Both confirmed on `4f9abdef3c`, fixed in
`f9584ff4bf`.

## `probe/`: on `4f9abdef3c`

`probe-test.cpp` (run as a test of `libseqarrange_tests`), output `probe-4f9abdef3c.txt`:

- The quadrilateral (-25,-25), (25,-25), (0, 0.45 + i * 0.005), (-25,25) mm, i = 0..99, centred
  and moved 1060 mm from its origin, with a small square printed after it on a 51 x 51 grid of
  offsets (-50..50 mm, step 2 mm): 6000 layouts that the centred object flags are cleared by the
  moved one, the first at i = 74. (The containment count printed before it, 200 of 200, is an
  artifact of the probe: it moved the zones of the moved object back twice. The verdict sweep is
  the measurement.)
- A 10 mm footprint 2140 mm left of its origin: the arrange returned the placement x -2030067296, a
  wrap of 32-bit `coord_t` when the shift is carried back.

## `after/`: head `f9584ff4bf`

- `libseqarrange-range.txt`: the interface test, including the quadrilateral over the same 100
  cases (moved object prepared bit for bit as the centred one, identical verdicts over the full grid
  for i = 74) and the out-of-range report for positions leaving `coord_t`.
- `libseqarrange.txt`, `sequentialprint.txt`, `sequentialarrange.txt`: pass.
- `boundary-sweep.txt`: the sweep of round 1 still gives the steps of the base (530, 651, 370,
  729).
- `ctest.log`: full ctest at -j4, 22 of 22 suites passed.
