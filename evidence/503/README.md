# #503: CLI default log level

Base ("before"): fork master `138398fa5a`. Fix ("after"): `6ebdf0f23c` (branch `fix/503-cli-default-loglevel`).

`scripts/levels.sh <launcher executable> <new output dir>` runs the given Linux build in a
throwaway profile (its own scratch directory, X display and test port) and counts the log lines
per level on stderr:
- the command line: `--info` on a small STL by default, with `--loglevel 3`, with
  `SLIC3R_LOGLEVEL=3`, and with both (`SLIC3R_LOGLEVEL=3 --loglevel 1`);
- the desktop app: a headless start-up until it reports ready.

![levels](levels.png)

| | before | after |
|---|---|---|
| command line, default | info and warning lines | errors only |
| `--loglevel 3` / `SLIC3R_LOGLEVEL=3` | info | info (unchanged) |
| `SLIC3R_LOGLEVEL=3 --loglevel 1` | errors only | errors only (unchanged) |
| desktop app, default | info | info (unchanged) |

The 6 error lines in every command line run are D-Bus errors of the headless test container
(no session bus). They are real errors, so the command line still reports them.

Automated tests: `src/slic3r-shared/test/Slic3r/App/StartupLogLevelTests.cpp` (`[log]`, the
defaults of both applications and both overrides) and the case "Launcher command line logs errors
only by default" in `src/slic3r-app-launcher/test/Slic3r/App/Launcher/LauncherOutputTests.cpp`.
That launcher case fails on the base, and all of them pass with the fix.
