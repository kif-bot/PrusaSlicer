# #699 review round 2: evidence

- Head: branch `epic/7-699-gantry-zones`, e69eb7da14 (on 81baa08f79, on master e6c120dae6).
- The rendering is that of round 1 (`../r1/`): round 2 changes tests, the order of the trapping
  list and when an empty fill is built, not what is drawn.

## Images

Crops of the bed from the full screenshots of the setup of `../README.md`: master e6c120dae6
(`../before/`, left) and the plater since round 1 (`../r1/after/`, right).

- `compare-before-after-tall-2-drag-second.png`: 150 mm box printed first, the 10 mm box dragged.
- `compare-before-after-tall-3-drag-first.png`: the 150 mm box dragged, printed first.
- `compare-before-after-short-2-drag-second.png`: 15 mm box printed first, the 10 mm box dragged.
- `after-multi-drag-short.png`: three 150 mm boxes printed first, the 10 mm box dragged (round 1
  only; before, only the nozzle outlines were drawn).

## Tests (Release build of the head)

- `fff-sequentialprint.txt`: `[SequentialPrint]`, 7731 assertions in 23 test cases, all passed.
  The check-agreement tests of the CORE One and the MK4S use the single-pass hulls; the hull tests
  run with TBB's ranges and with ranges of one triangle, and assert that the check's hull lies in
  the single-pass hull.
- `shared-sequentialclearance.txt`: `[SequentialClearance]`, 458 assertions in 12 test cases, all
  passed.
- `ctest.txt`: the full ctest at -j4: 22/22 passed.
