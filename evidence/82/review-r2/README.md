# #82: review round 2 of the PR

Before: 27bb54a76a (head reviewed in round 2). After: d473213c42 (new head of `epic/3-cli-multi-bed`).

## CLI transcript (`run-r2.sh`)
`run-r2.sh <cli-binary> <work-dir>` uses `../make_models.py` and makes the same two-bed project as
`../review-r1/run-r1.sh` (four 200x90 mm plates, MK4 profiles). The slicing runs use the configuration
stored in the project (see #480 for the profile options).

| Finding | Scenario | before | after |
|---|---|---|---|
| Blocking 2 | format `job` (no extension), `-o out/result.bgcode` | binary G-code | ASCII G-code, as configured |
| Blocking 1 | bed 1 to `part.gcode`, bed 2 to `alias.gcode`, a symbolic link to `part.gcode` that does not exist yet | both "exported", exit 0, the link is replaced by a regular file | collision, exit 1, nothing written, link kept |
| Blocking 1 (cleanup) | bed 1 named before slicing, bed 2 after slicing, same name; an unrelated existing file | collision, nothing written | collision, the file reserved for bed 1 is removed again, the existing file is kept unchanged |
| Should-fix 1 | format `{if bed_number == 1}Part{else}part{endif}.gcode`; `--export-stl` of `a/Part.stl` and `b/part.stl` | collision, nothing written | two files each (case-sensitive file system) |
| Should-fix 4 | format `{"bed_number"}.gcode` | collision, nothing written | `bed_number_bed1.gcode`, `bed_number_bed2.gcode` |

On Linux the exporter replaces a symbolic link at the destination by the new file (the rename
replaces the link, and so does the copy used when the temporary folder is on another file system),
so the base does not overwrite bed 1 in the symbolic link scenario; it reports success, destroys the
link and writes bed 2 elsewhere than the link points. The aliases that do overwrite a bed (names in
two Unicode normalizations on APFS, names differing in case on NTFS or APFS) cannot be created on a
Linux file system; the reservation handles them the same way, see the PR description.

## Tests
- `cli-tests.txt`: `slic3r-app-cli-tests`. Before: the CLI tests of the new head built against
  27bb54a76a (the new `OutputFileReservationsTests.cpp` needs the new code and is not part of it):
  4 of 41 test cases fail, 10 assertions: the `{"bed_number"}` format, names differing in case
  (beds and model export), the symbolic link to a file that does not exist yet, the extensionless
  format with `-o result.bgcode`, and `--center` with a disabled copy far from the bed (with and
  without arranging). After: all 47 test cases pass (474 assertions), including the new
  `OutputFileReservations` unit tests (symbolic links to a directory and to a missing file, hard
  link, `..`, relative and absolute path, case, cleanup, existing files kept).
- `parser-tests.txt`: the new `PlaceholderParser` test of the variables a template reads (new API,
  after only).
- `ctest-summary.txt`: full ctest on the new head, 16/16 suites passed.

Should-fix 3 (each name made once) has no before/after reproducer: the names differ between two
evaluations only through the time placeholders, and the clock cannot be set in tests.
