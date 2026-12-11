# #629: files written aside are renamed into place without checking the write

Base: fork master `1b03eec937`. Head: `a664bcb98c` (branch `fix/629-checked-writes-before-rename`). Linux, Release build.

## Reproducer

Unit tests that make the write fail part way with a file size limit (`RLIMIT_FSIZE`, as on a full disk; `ScopedFileSizeLimit`). They also run as root.

| Test | Suite | Writer |
|---|---|---|
| PresetUpdater keeps a file whose download cannot be written | `slic3r-shared-tests` | `OnlinePresetUpdaterRepository::get_file_inner()` |
| A certificate file which cannot be stored is reported | `slic3r-shared-tests` | `ConnectLocalTrust` `write_file()` (candidate certificate) |
| An avatar picture which cannot be written is not kept | `slic3r-shared-tests` | `UserAccountCommunicationBase::on_avatar_success()` |
| Font list cache which cannot be written is not kept | `slic3r-shared-wx-tests` | `FontManager` cache (`fonts.cereal`) |

"Before" is the base with only the new tests applied; "after" is the head.

## Results

- [before/new-tests.txt](before/new-tests.txt): all 4 tests fail on the base.
  - updater: `get_file()` succeeds, and the target holds half of the download instead of the previous file;
  - certificate: no error; the trust is set, and the candidate is cut;
  - avatar: the partial picture stays;
  - font cache: the partial cache stays.
- [after/new-tests.txt](after/new-tests.txt): all 4 tests pass on the head (41 assertions).
- [after/ctest.txt](after/ctest.txt): full `ctest -j4` on the head with `SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1`: 22/22 suites pass.

The long string of the failed download in the "before" output is abridged. Paths are relative to the source tree.

## Steps

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cd src/slic3r-shared && ../../build/src/slic3r-shared/slic3r-shared-tests "PresetUpdater keeps a file whose download cannot be written,A certificate file which cannot be stored is reported,An avatar picture which cannot be written is not kept"
cd src/slic3r-shared-wx && xvfb-run -a ../../build/src/slic3r-shared-wx/slic3r-shared-wx-tests "Font list cache which cannot be written is not kept"
SLIC3R_TEST_REQUIRE_OFFSCREEN_GL=1 ctest --test-dir build -j4 --output-on-failure
```
