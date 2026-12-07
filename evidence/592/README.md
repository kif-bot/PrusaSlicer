# #592: A favourite printer can resolve to another printer configuration than the user's

Fixed in PR #599 (commit `5d44e31c14`, branch `epic/5-592-favourite-config`, on master
`1232c88ca7`). "Before" is that master.

## Desktop app

`reproducer/run-592.sh` starts the desktop app headless (Xvfb, in-app test server, throwaway
profile) twice with the same profile:

1. `steps-startup-first.json`: welcome wizard, offline mode, choose a **Prusa XL 5T** and give
   its fifth tool another nozzle (0.5 here), finish; select presets; quit with Menu > Exit
   (Ctrl+Q) (`1-configured.png`). The wizard makes the XL printer preset the favorite.
2. The stored selection (`preset_selection.json`) is removed. `printer_configs.json` stays: it
   has the user's XL 5T and the XL 1T and XL 2T as their templates make them
   (`printer_configs.json` in each folder).
3. `steps-592-second.json`: start again (`s1-start.png`).

| at the second start | before | after |
|---|---|---|
| printer configuration | Prusa XL 2T 0.4, 0.4 | Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.5 |

![start without a stored selection, before and after](start-before-after.png)

The presets are the defaults of that printer: the stored selection is gone.

Screenshots: before [configured](before/1-configured.png), [start](before/s1-start.png); after
[configured](after/1-configured.png), [start](after/s1-start.png).

## Unit tests

`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetStatePersistenceTests.cpp`, 6 test cases tagged
`[FavoritePrinterConfig]`. The XL printer preset is the favorite; the XL 1T, 2T and 5T
configurations have it.

At a start without a stored selection (the file removed, the printer configurations stored):

- the XL 5T the user changed, and the XL 1T and 2T as their templates make them: the XL 5T;
- an XL 2T and an XL 5T the user changed: the first one by name (nothing tells which one was
  used last);
- only configurations as their templates make them: the first one by name, as before.

A new project without a last selection (the active project has a printer configuration of its
own, from a project file):

- an XL 2T and an XL 5T the user changed: the one of the selection stored last, both ways round;
- the XL 5T the user changed, and an XL 2T as its template makes it stored last: the XL 5T;
- only configurations as their templates make them, the XL 5T stored last: the first one by
  name, as before.

- before (`before/unit-tests.txt`): master with the new tests. The three cases that need the
  change fail; the three that describe what does not change pass.
- after (`after/unit-tests.txt`): all 39 test cases of `[PresetStatePersistence]` pass.
- mutations (`after/mutations.txt`): each part of the change reverted on its own makes at least
  one test case fail.
- Full test suite on a clean build of the PR head: all suites pass (`after/ctest-summary.txt`).

## Run it

Copy `reproducer/` to `evidence-592/` in a checkout with a build in `build/`, then:

    sh evidence-592/run-592.sh build evidence-592/out

It needs Xvfb, openbox, xdotool and dbus-run-session.
