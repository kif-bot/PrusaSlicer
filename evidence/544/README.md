# #544: A new project does not keep the selected printer and presets

Base ("before"): fork master `0c6aaad790`. Fix ("after"): the first round of the PR on the same
base. The PR head after review round 1 is `9eedfa4c97` (branch `epic/5-544-new-project-selection`,
on master `b22a53c438`, which adds only a dialog change, #548). The undo check, the unit tests
and the full test suite below ran on that head; the screenshots of the three new-project paths
are of the first round, whose visible result round 1 does not change.

## Desktop app

`reproducer/run-544.sh` starts the desktop app headless (Xvfb, in-app test server, throwaway
profile) and runs `reproducer/steps-544.json`:

1. Welcome wizard, offline mode, choose a **Prusa XL 5T** and give its fifth tool another
   nozzle, finish; select the **0.25mm** print preset and **Prusament PLA Blend** for material 5
   (`1-configured.png`).
2. Click the **"+"** next to the project tabs (`2-plus.png`).
3. **File > New project** (`3a-file-menu.png`, then `3-new-project.png`).
4. Close the two new tabs, then the first project, the last one, discarding its unsaved
   changes. The app makes a new project in its place (`5-after-closing.png`).
5. Quit with Menu > Exit (Ctrl+Q).

| new project made by | before | after |
|---|---|---|
| "+" next to the tabs | Prusa CORE One & One+ 0.4 HF, 0.20mm BALANCED, Prusament PLA | Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.5, 0.25mm, tools 0.25mm STRUCTURAL / SPEED, material 5 Prusament PLA Blend |
| File > New project | Prusa CORE One & One+ 0.4 HF, 0.20mm BALANCED, Prusament PLA | the same as the "+" |
| closing the last project | Prusa CORE One & One+ 0.4 HF, 0.20mm BALANCED, Prusament PLA | the same as the "+" |

![new projects, before and after](new-project-before-after.png)

Full size: "+" [before](before/2-plus.png), [after](after/2-plus.png); New project
[before](before/3-new-project.png), [after](after/3-new-project.png); closing the last project
[before](before/5-after-closing.png), [after](after/5-after-closing.png).

The nozzle the wizard combo box picks for tool 5 varies between runs (0.5 here); what counts is
that the new project has the same one.

## Undo in a new project (review round 1)

`reproducer/run-undo.sh` (`steps-undo.json`), on the PR head: the same XL 5T setup, then "+",
File > Import (Ctrl+I) of an STL into the new tab, then Undo (Ctrl+Z).

| step | printer | print preset | material 5 | objects |
|---|---|---|---|---|
| [after "+"](undo/u1-plus.png) | Prusa XL 5T | 0.25mm | Prusament PLA Blend | none |
| [after the import](undo/u2-imported.png) | Prusa XL 5T | (object selected) | | temp_tower-base.stl |
| [after undo](undo/u3-undone.png) | Prusa XL 5T | 0.25mm | Prusament PLA Blend | none |

With the first round's code, the first undo in a new tab gave the CORE One back: the undo store
took its first snapshot before the selection was applied. The unit test with the desktop undo
store shows it (`after/round1-before-tests.txt`).

## Unit tests

`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetStatePersistenceTests.cpp`, tag
`[NewProjectSelection]` (9 test cases), runs the application's preset and project part on a data
folder with the profiles shipped with the application. It covers "+" and New project (both call
`new_project()`), closing the last project, models imported into a new project, unsaved changes
(not carried over), the next start after a new project (selection A on disk, B in the project,
B after the restart), the start rule without a last selection (also a favorite XL, #584), the
command line rule (unchanged), undo with the desktop undo store, and a listener which selects
another project while the new one is loaded.

- before (`before/unit-tests.txt`, the first 7 test cases): the base commit plus the tests and
  the new method of `PresetInteractor` as a no-op. 5 of 7 test cases fail (25 of 123 assertions). The two that
  pass describe what does not change: the start rule without a last selection and the command
  line application.
- the first round's code with the round-1 tests (`after/round1-before-tests.txt`): the undo,
  listener and favorite test cases fail (3 of 9).
- review round 1 (`after/round1-mutations.txt`): each fix reverted on its own; each one makes at
  least one test case fail.
- after (`after/unit-tests.txt`): all 31 test cases of `[PresetStatePersistence]` pass
  (541 assertions).
- Full test suite on a clean build of the PR head: 18 of 18 suites pass (`after/ctest-summary.txt`).

## Run it

Copy `reproducer/` to `evidence-544/` in a checkout with a build in `build/`, then:

    sh evidence-544/run-544.sh build evidence-544/out
    sh evidence-544/run-undo.sh build evidence-544/undo

It needs Xvfb, openbox, xdotool and dbus-run-session.
