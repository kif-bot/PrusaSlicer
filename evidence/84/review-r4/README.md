# #84, review round 4

Answers review round 4 of PR #471. "Before" is the head reviewed in round 4 (91882b5747) with the
new tests of e821ce6c50 compiled in; "after" is the new head (1c7f13689d). Linux, Release build.

## Finding 1: a path that does not resolve as a whole was replaced by its lexical normalisation

`missing/../../part.stl`, given in `dir-<FF>` next to which `part.stl` exists, while `missing` does
not exist. `weakly_canonical()` dropped both `missing` and `dir-<FF>` lexically and named
`part.stl`; the path itself names no file. Fixed in e821ce6c50: only a path which `canonical()`
resolves as a whole is substituted.

- `before/before-tests.log`: `[AppInstance],[FileOpen],[OpenRequestQueue]` on 91882b5747 with the
  new case: 2 of 55 cases fail, 4 assertions (the forwarded path and the command line both pick the
  existing `part.stl`).
- `after/after-tests.log`: the same on the new head: 55 cases, 485 assertions, all pass.

## Finding 2: tests with names that are not valid UTF-8 fail where the file system rejects them

APFS rejects such a name (`EILSEQ`), HFS+ stores it escaped. 1c7f13689d probes the temporary
directory and skips these tests with a message where the name is not stored as given.
Reproduced on Linux with `reproducer/reject_invalid_utf8.c`, a preload library that makes `mkdir`,
`symlink` and file creation fail with `EILSEQ` for names containing the byte 0xFF:

    cc -shared -fPIC -o reject_invalid_utf8.so reject_invalid_utf8.c -ldl
    LD_PRELOAD=$PWD/reject_invalid_utf8.so slic3r-shared-tests '[AppInstance],[FileOpen],[OpenRequestQueue]'

- `before/before-tests-rejecting-fs.log`: 2 cases fail in their setup in `create_directory()`.
- `after/after-tests-rejecting-fs.log`: 51 pass, 4 skipped with "The file system does not store a
  name which is not valid UTF-8 as it is.", none fail.

## Full suite

`after/ctest.log`: full `ctest` on the new head, 15/15 suites passed.
