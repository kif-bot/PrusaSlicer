# #447: CLI log output on stdout even with `--loglevel 0`

Base ("before"): fork master `8e7238a5ff`. Fix ("after"): `cd6e0cbd66` (branch `fix/447-cli-log-stdout`).

Reproducer: `scripts/run.sh` runs the Linux command line build in a throwaway profile
(`--datadir` plus HOME/XDG pointing to a temporary directory, no `SLIC3R_LOGLEVEL`) on a 20 mm
ASCII STL cube, and saves stdout, stderr and the exit code of each command separately:

- `--loglevel 0 --info cube.stl`
- `--info cube.stl` (default log level)
- `--query-printer-models`, then checks that stdout parses as JSON

| | before | after |
|---|---|---|
| `--loglevel 0 --info`: log lines on stdout | 1 (`Platform: Linux`) | 0 |
| `--loglevel 0 --info`: log lines on stderr | 0 | 0 |
| `--info`: log lines on stdout / stderr | all on stdout | 0 / all on stderr |
| `--query-printer-models`: stdout is valid JSON | no | yes |

![before](before.png)
![after](after.png)

Desktop app: `scripts/desktop.sh` starts the desktop app headless with the in-app test server,
waits until it reports ready, quits it, and counts log lines (`desktop-summary.txt`):

| | before | after |
|---|---|---|
| log lines on stdout | 73 | 0 |
| log lines on stderr | 0 | 73 |
| log lines in `shared_runtime/log.txt` | 72 | 72 |

The automated reproducer is `src/slic3r-app-launcher/test/Slic3r/App/Launcher/LauncherOutputTests.cpp`
(tag `[log]`): 2 test cases, 5 failed assertions on the base, all pass with the fix.
