# #99 Sequential-print arrange: evidence

The sequential arrange is restored in several slices of epic #7. This
directory collects the evidence of each slice.

## S1: libseqarrange builds again

Before (base 093a4bd184): `before/s1-cmake.txt`. The sequential solver is
commented out of the build, and it links libslic3r.

After (branch `epic/7-s1-libseqarrange`): a full build and `ctest -j16`.
`after/s1-ctest.txt` lists 19 test executables, all passed, including
`libseqarrange_tests`. `after/s1-libseqarrange-tests.txt` is the direct run
of the suite with the ctest filters (`~[Slow] ~[NotWorking]`): 25 test cases
and 1216 assertions passed.
