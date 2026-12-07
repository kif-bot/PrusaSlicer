# #509: User state files written atomically (PR #636)

Before: fork master `f4235160ee` plus the new test files (they do not change the application). After: PR head `e8f9bb3f14` (tested on the same commits before a rebase onto `cf68f5fb14`, which only adds an unrelated test file). Linux, Release.

The writers are library code without a user interface of their own, so the reproducers are unit tests. A write which fails part way is produced with a file size limit (`RLIMIT_FSIZE`, the write fails with `EFBIG` after the bytes up to the limit, as on a full disk), see `Tests::ScopedFileSizeLimit`.

Command (both builds):

```
slic3r-shared-tests "A rename which fails keeps the target,A renamed file replaces the target,Writing a file fails if the data cannot be written,PresetUpdater keeps the stored sources when they cannot be written,Text styles which cannot be stored keep the stored file,PresetBundle caching reports a failure to write the cache file" --reporter compact
```

| test | writer | before | after |
|---|---|---|---|
| A rename which fails keeps the target | `Biz::Utils::rename_file()` | fails: the target is **deleted** (`"" == "old"`) | passes |
| A renamed file replaces the target | `Biz::Utils::rename_file()` | passes | passes |
| Writing a file fails if the data cannot be written | `Yaml::write_file()` (user presets) | fails: the file holds the partial new content (`"xxxxxxxxxxxx"`) | passes, `WriteError`, previous content kept |
| PresetUpdater keeps the stored sources when they cannot be written | `RepositoryManifest.json` | fails: no error reported, the manifest is **cut** after half its size | passes, error reported, manifest kept |
| Text styles which cannot be stored keep the stored file | text styles | fails: the style file is cut | passes |
| PresetBundle caching reports a failure to write the cache file | bundle cache | fails: the cache is cut | passes |

Outputs: `before/new-tests.txt` (5 of 6 test cases fail), `after/new-tests.txt` (all pass). Binary file contents in the output are shown with `.` for NUL bytes and `?` for other non-printable bytes; absolute paths are removed.

Full `ctest` on the PR head: 20/20 suites pass.
