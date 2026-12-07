# #99 Sequential-print arrange: evidence

The sequential arrange is restored in several slices of epic #7. This
directory collects the evidence of each slice.

## S1: libseqarrange builds again

Before (base 81b7d05616, master): `before/s1-cmake.txt`. The sequential solver is
commented out of the build, and it links libslic3r.

After (PR #574 head 5d0e5cebed, rebased on 81b7d05616): a full build and `ctest -j16`.
The review rounds then added `<iostream>` includes for Debug builds and a project
prefixed include guard (e9214b1be6: a Debug build of `libseqarrange`,
`sequential_decimator` and `libseqarrange_tests` and the full Release ctest pass),
and the branch was rebased on master 0c6aaad790 (bc3d40432d). The full ctest of
the stack on top of it (S3 head d260138cc6, fresh build directory) passes 19 of 19,
see `evidence/100/after/ctest.txt`.
`after/s1-ctest.txt` lists 19 test executables, all passed, including
`libseqarrange_tests`. `after/s1-libseqarrange-tests.txt` is the direct run
of the suite with the ctest filters (`~[Slow] ~[NotWorking]`): 25 test cases
and 1216 assertions passed.
