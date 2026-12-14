# #766 phase A: analysis (no build)

A Python model of the libseqarrange check polygon (`model/seqsim.py`: the Douglas-Peucker
decimation, the growth for containedness, the envelope with its margin) reproduces the issue: the
hexagon of #766 under noise of +-1e-6 mm moves the check polygon by 2.11 mm (C++ test output of
#736: 2.099 mm).

Root cause: the check polygon is `hull(envelope, D)`, where D is the decimated polygon as of 2.9.7.
D is discontinuous in the input: a tie between two vertices equally far from a chord, or a vertex
exactly at the decimation tolerance, decides which vertices are kept; the growth then needs a
different number of steps (hexagon: 6 kept, 1 step; 5 kept, 97 steps; 4 kept, 139 steps = 2x).
Symmetric hulls (CAD shapes, sampled ellipses) have exact ties, so this is common, not exotic.

A check that contains D of its own input and is stable under noise must contain D of every input
within the noise at a tie, i.e. the union of the branches of the decimation there.

Results (`results/`):
- `hexagon-766.txt`: the fixture, 200 seeds.
- `stability-noise-*.txt`: 200 random hulls (generator as in the #736 test), 4 noisy copies each:
  hulls whose check polygon moves by more than 0.1 mm; "current" vs option A (union of the
  near-tie branches, at most 256).
- `options-shapes.txt`: sizes of the check polygon per option for typical shapes.

Reproduce: `cd model && python3 -B stab.py 1 200`, `python3 -B optB.py`.
