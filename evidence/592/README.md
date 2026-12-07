# #592 and #600: A favourite printer resolves to another printer configuration than the user's

Fixed in PR #599 (commits `5d44e31c14`, `b55d2e3bb4` and `86d4ebb035` for #592, `963609923b` for
#600, branch `epic/5-592-favourite-config`, on master `1232c88ca7`). "Before" is that master.

The rule: of the printer configurations which have the favourite printer preset, the one it was
made a favourite in (stored with the favourite since #600); otherwise, of those used in this
session (selected, or active again by another tab or undo), the one used last; otherwise that of
the selection read at the start; otherwise the first one by name, as before.

## Desktop app

`reproducer/run-600.sh` starts the desktop app headless (Xvfb, in-app test server, throwaway
profile) twice with the same profile:

1. `steps-wizard-default.json`: welcome wizard, offline mode, choose a **Prusa XL 5T** with its
   default nozzles, finish; select presets; quit with Menu > Exit (Ctrl+Q)
   (`1-configured.png`). The wizard makes the XL printer preset a favourite.
   `favorites.txt` lists the favourites in the settings file and the XL printer
   configurations of `printer_configs.json`: the XL 5T as the wizard made it, and the XL 1T and
   2T as their templates make them.
2. The stored selection (`preset_selection.json`) is removed.
3. `steps-592-second.json`: start again (`s1-start.png`).

| | before | after |
|---|---|---|
| favourite in the settings file | the XL printer preset | the XL printer preset, with the id of the XL 5T configuration (`printer_favorite_config_ids`) |
| printer at the second start | Prusa XL 2T 0.4, 0.4 | Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.4 |

![start without a stored selection, before and after](start-before-after.png)

The presets are the defaults of that printer: the stored selection is gone.

Screenshots: before [configured](before/1-configured.png), [start](before/s1-start.png); after
[configured](after/1-configured.png), [start](after/s1-start.png).

## Unit tests

- `src/slic3r-shared/test/Slic3r/Biz/Preset/PresetStatePersistenceTests.cpp`, tag
  `[FavoritePrinterConfig]`, 9 test cases. The XL printer preset is the favourite; the XL 1T, 2T
  and 5T configurations have it, all as their templates make them.
  - The configuration it was made a favourite in wins over the first one by name (a start
    without a stored selection) and over the one used last (a new project from a project with a
    printer configuration of its own).
  - Without it (a favourite of an earlier version, or its configuration is gone): the one used
    last, kept when a printer configuration is selected, without storing in between, and
    following the next selection.
  - Until a printer configuration is selected, the one used last is that of the selection read
    at the start.
  - Without either: the first one by name, as before.
  - Review round 2: a printer without the favorite printer preset used later (a CORE One) hides
    neither the XL used before it nor that of the selection read at the start; an existing tab
    selected again, undo, and the printer the welcome wizard selects count as used; the one used
    later wins over one used before it.
- `src/slic3r-shared/test/Slic3r/App/AppSettingsAdvancedTests.cpp` and
  `AppConfigPersistenceTests.cpp`: the star stores the configuration and forgets it when the
  favourite is removed; the welcome wizard's favourites (cleared, then added) have their
  configurations; favourites of an earlier version load and are written back as they are
  (another favourite does not change them); an unreadable `printer_favorite_config_ids` is
  reported and the favourites still load.
- after (`after/unit-tests.txt`): all of them pass on a clean build of the PR head.
- mutations, round 1 (`after/mutations.txt`): each part of the change reverted on its own makes
  at least one test case fail.
- mutations, round 2 (`after/mutations-round2.txt`): the previous head and each part of the
  round-2 change reverted on its own make a test case fail, except two mutations that the tests do
  not detect (explained there): the rank of the selection read at the start, which matters only
  when the saved configuration becomes usable later in the session (not tested), and the
  exclusion of printer configurations of a project only, which changes no result.
- Full test suite on a clean build of the PR head: all suites pass (`after/ctest-summary.txt`).

## Run it

Copy `reproducer/` to `evidence-592/` in a checkout with a build in `build/`, then:

    sh evidence-592/run-600.sh build evidence-592/out

It needs Xvfb, openbox, xdotool and dbus-run-session.
