# #544: A new project does not keep the selected printer and presets

Base ("before"): fork master `0c6aaad790`. Fix ("after"): the change of the PR on the same base.
The PR head (`9430dbfb64`, branch `epic/5-544-new-project-selection`) is the same change rebased onto master `b22a53c438`, which adds
only a dialog change (#548); the unit tests and the full test suite below ran on the PR head.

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

## Unit tests

`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetStatePersistenceTests.cpp`, tag
`[NewProjectSelection]` (7 test cases), runs the application's preset and project part on a data
folder with the profiles shipped with the application. It covers "+" and New project (both call
`new_project()`), closing the last project, models imported into a new project, unsaved changes
(not carried over), the next start after a new project, the start rule without a last selection
and the command line rule (unchanged).

- before (`before/unit-tests.txt`): the base commit plus the tests and the new method of
  `PresetInteractor` as a no-op. 5 of 7 test cases fail (25 of 123 assertions). The two that
  pass describe what does not change: the start rule without a last selection and the command
  line application.
- after (`after/unit-tests.txt`): all 29 test cases of `[PresetStatePersistence]` pass
  (479 assertions).
- Full test suite on a clean build of the PR head: 18 of 18 suites pass (`after/ctest-summary.txt`).

## Run it

Copy `reproducer/` to `evidence-544/` in a checkout with a build in `build/`, then:

    sh evidence-544/run-544.sh build evidence-544/out

It needs Xvfb, openbox, xdotool and dbus-run-session.
