# #587: Undo after a start restores another printer than the restored one

Fixed in PR #583 (commit `7e2e2eb626`, branch `epic/5-544-new-project-selection`, on master
`b22a53c438`). "Before" is the previous head of the PR, `9eedfa4c97`, which has the same start
as master (#546): the first project got the default or the favorite printer, the undo store took
its first snapshot, and only then the stored selection was restored.

## Desktop app

`reproducer/run-startup-undo.sh` starts the desktop app headless (Xvfb, in-app test server,
throwaway profile) twice with the same profile:

1. `steps-startup-first.json`: welcome wizard, offline mode, choose a **Prusa XL 5T** and give
   its fifth tool another nozzle, finish; select the **0.25mm** print preset and **Prusament PLA
   Blend** for material 5; quit with Menu > Exit (Ctrl+Q).
2. `steps-startup-second.json`: start again (`s1-start.png`), File > Import (Ctrl+I) of an STL
   (`s2-imported.png`), then Undo (Ctrl+Z) (`s3-undone.png`).

| after the undo | before | after |
|---|---|---|
| printer | Prusa XL 2T 0.4, 0.4 | Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.5 |
| print preset | 0.20mm | 0.25mm |
| material 5 | (no tool 5) | Prusament PLA Blend |

Before, the undo brings back the printer the first project had before the restore. With this
profile that is the favorite printer (the wizard makes the chosen printer the favorite, and
#584 finds it in the first XL configuration, the XL 2T). On master it is the default CORE One.
The printer group in the object list still shows the XL 5T before, so the two disagree.

Screenshots: before [start](before/s1-start.png), [imported](before/s2-imported.png),
[undone](before/s3-undone.png); after [start](after/s1-start.png),
[imported](after/s2-imported.png), [undone](after/s3-undone.png).

## Unit tests

`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetStatePersistenceTests.cpp`:

- "Undo after the start keeps the restored printer and presets": a stored XL selection, the
  desktop undo store (`App::Undo::Store`), an imported model, then undo. Before
  (`before/unit-tests.txt`): it fails, the selection after the undo is the default printer.
- "A stored printer preset which no longer exists is replaced by another one of its printer
  configuration": the report of the printer slot, which no test covered (see the mutations).
- after (`after/unit-tests.txt`): all 33 test cases of `[PresetStatePersistence]` pass (584
  assertions), with the restore tests of #546 unchanged.
- mutations (`after/mutations.txt`): each part of the fix reverted on its own; each one makes
  at least one test case fail.
- Full test suite on a clean build of the PR head: 18 of 18 suites pass
  (`after/ctest-summary.txt`).

## Run it

Copy `reproducer/` to `evidence-587/` in a checkout with a build in `build/`, then:

    sh evidence-587/run-startup-undo.sh build evidence-587/out

It needs Xvfb, openbox, xdotool and dbus-run-session.
