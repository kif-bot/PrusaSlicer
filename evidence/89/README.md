# #89: Service setup is forgotten on every start

Part of epic #5 (E05). Fixed by "Fix #15804: AppConfig: Save a changed setting within a second, not only at exit" and "AppConfig: Keep the settings another instance saved meanwhile". A damaged settings file reset the services as well; that path is fixed by #90, see `../90/README.md`.

## Environment
- **before:** `master` at 9a4c6439f7 (3.0.0-alpha15), Linux x86_64, Release build
- **after:** branch `epic/5-settings-persistence` (PR for epic #5), same build configuration. The desktop runs and unit tests were repeated on the head after review round 2, from a clean build.
- **Desktop application:** runs under Xvfb and is driven through its test server (`--test`). It uses a throwaway profile seeded as after a first run that disabled the services (`../90/reproducer/seed.json`): `enable_prusa_account=false`, `enable_printables=false`, `initialized=true`.

## Reproducer
`../90/reproducer/s89.sh`:
1. Open Preferences > Services and enable "Printables" and "Prusa Account and Prusa Connect", as in the report.
2. Close Preferences. 3 s later, end the process with SIGKILL. This stands for any end that is not a normal close of the main window: a crash, a forced quit, a logout or shutdown that kills the process.
3. Start the application again and open Preferences > Services.

## Result

![Preferences after the restart, before/after](after-restart-before-after.png)

- **before:** a changed setting lives only in memory until the main window closes normally or the static destructor runs, and neither happens here. Both services are off again after the restart, as reported. See `before/transcript.txt` and `before/2-services-enabled.png` / `before/3-services-after-restart.png`.
- **after:** the application saves changed settings once a second (`AppConfig::save_if_changed()` from a timer, as 2.9.7 saved a changed config on idle). Both services stay enabled. See `after/transcript.txt` and the screenshots.

Unit tests (`before/unit-tests.txt`, `after/unit-tests.txt`), both fail before and pass after:
- "An instance which changed nothing does not overwrite the settings at exit". Before the fix, every instance wrote its whole copy of the settings at exit, so a second instance undid the changes of the first.
- "Two instances keep each other's changes". With a save every second, a second instance that changes anything would otherwise write its stale copy over the first instance's change. A save now reads the file again and writes only the settings this instance changed, also in all its later saves. Two saves at the same moment can still lose one change, because there is no lock (as in 2.9.7).
- "Two instances started from the backup keep each other's changes": the same for two instances that both restored the settings from the backup.

## Not verified here
The report is from macOS. Only Linux was run, so it is not confirmed which end of the process lost the setting on the reporter's Mac. The code shows that every path except a normal close of the main window lost it. After the fix, a changed setting no longer depends on how the application ends. The Prusa Account sign-in itself (the token) is stored separately and was not part of this test.
