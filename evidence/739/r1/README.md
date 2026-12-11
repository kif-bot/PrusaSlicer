# Evidence r1: tests for review r1 of #892 (S-1, N-1, N-2, N-4)

Three test-only commits on `403ad2803c`. No production code changed.

| Commit | Item | What |
|---|---|---|
| `867940cf5a` | S-1 (#835) | The shift-decision sweep also covers a round object of 200 mm with 128 vertices, and a tall 100 mm square at every level, box levels included |
| `848e60b965` | N-1, N-2 (#739) | The `if (bed_count == 1)` guards are now REQUIREs. The arrange without rotations is pinned to one outcome. New section: an instance 2200 mm tall is reported by name |
| `eecd972c5d` | N-4 (#739) | CLI test: a 3MF with a mesh 2200 mm from its origin gives a warning by name; with `--fail-on-sequential-collision` it gives the collision exit code |

## How it was run

- "before" is master `a7338c879c` plus the test files of the branch, including these three commits, without the fixes.
- "after" is the head of the branch, `eecd972c5d`.
- Both are Release builds in `build`.
- Each log is the output of one test binary with a Catch2 filter:
  - `libseqarrange_tests` for the files that start with `S1`;
  - `slic3r-app-cli-tests` for `N4-cli`;
  - `fff_print_tests` for all the others.
- `fff-SequentialPrint-all.log` runs the whole `[SequentialPrint]` tag.
- The fff and CLI "after" logs were run on a build whose test sources match the head. The only later change was the rename of one libseqarrange section, made so it could be filtered without a comma.

## Results

| Test (log) | Before | After |
|---|---|---|
| `S1-A-20-mm-square...`: far edge 990–1010 mm | FAILED: 2 of 201 steps (1004.5, 1004.6 mm; check 0, arrange 994.5 / 994.6 mm) | passed: 145 in place, 56 moved, 2 in the band; 0.18 s |
| `S1-A-round-object...`: 200 mm round, far edge 975–1010 mm | FAILED: 14 of 351 steps (1001.7 to 1003.0 mm) | passed: 267 in place, 84 moved, 14 in the band; 1.2 s |
| `S1-A-tall-100-mm-square...`: all six levels, far edge 755–785 mm | FAILED: 5 of 301 steps (773.0 to 773.4 mm) | passed: 180 in place, 121 moved, 5 in the band; 0.7 s |
| `S1-whole-test`: the three sweeps | FAILED: 21 mismatches | passed (3420 assertions, 2.1 s) |
| `far-An-instance-taller-than-coordt...` (N-2): 1 mm prism 2200 mm tall | FAILED "The check did not fail" | passed: named by the check and by the input of the arrange |
| `far-A-footprint-16-m...` (N-1): bed count required | passed | passed |
| `far-An-object-far-from-its-origin...` (N-1): bed count required; without rotations, Done on one bed, unrotated, origin within coord_t, check clean | FAILED only at the pre-existing rotation assertion (rotation 0); the new assertions for the arrange without rotations pass on the base too | passed (108 assertions) |
| `far-The-spacing-grows...` (N-1): bed count required | FAILED (edge box not reported, as in round 0) | passed |
| `N4-cli` (N-4): warning by name, exit 0 | FAILED: no warning at all; the wrapped hull was checked silently and G-code written | passed |
| `N4-cli` (N-4): `--fail-on-sequential-collision` | FAILED: exit 0 and G-code written (expected 3, nothing) | passed |
| `fff-SequentialPrint-all` | 2 of 31 test cases failed | 31 of 31 passed (8428 assertions) |

Full ctest of the head, `-j4`: 22 of 22 suites passed (`after/ctest-summary.log`).

## Notes

- The CLI does not run the sequential arrange on such a mesh, so N-4 has no arrange case. A loaded 3MF implies `--dont-arrange`. STL, OBJ, STEP and SVG are centred around the origin of their mesh when they are loaded. Through the CLI, a mesh beyond `coord_t` is only checked, never arranged. The by-name arrange report is covered by the `ArrangeInteractor` test of round 0, which is the path the desktop uses.
- The round-0 PR text said the height check "would need a mesh over 2147 mm tall". That was wrong as a reason to skip it: a 2200 mm prism has 12 triangles. It is tested now.
- The before tall-square log is named `...-incl.log`. The after logs of all three S-1 sections were re-run on the head after the rename.
