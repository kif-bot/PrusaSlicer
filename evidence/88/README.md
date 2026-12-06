# #88: Printers and selected presets are lost between runs

Base ("before"): fork master `b9474888d8`. Fix ("after"): `5e1569e7c8` (branch
`epic/5-88-preset-selection`, after review round 1). The "after" runs were repeated on it; the
"before" runs are unchanged.

## Desktop app

`reproducer/run-pair.sh` starts the desktop app headless (Xvfb, in-app test server, throwaway
profile) twice with the same profile:

1. First run (`steps-first.json`): welcome wizard, offline mode, choose a **Prusa XL 5T** and
   give its fifth tool another nozzle, finish; select the **0.25mm** print preset and
   **Prusament PLA Blend** for material 5; quit with Menu > Exit (Ctrl+Q), discarding the
   empty project.
2. Second run (`steps-restart.json`): start again, take a screenshot, quit.

| | before | after |
|---|---|---|
| printer after the restart | Prusa CORE One & One+ 0.4 HF (the default) | Prusa XL 5T 0.4, 0.4, 0.4, 0.4, 0.5 |
| print preset after the restart | 0.20mm BALANCED (the default) | 0.25mm |
| material 5 after the restart | (no tool 5) | Prusament PLA Blend |

The nozzle the wizard combo box picks for tool 5 varies between runs (0.5 here); what counts is
that it is kept.

![restart, before and after](restart-before-after.png)

Before the restart: [before](before/1-configured.png), [after](after/1-configured.png).
After the restart: [before](before/2-after-restart.png), [after](after/2-after-restart.png).

`after/preset_selection.json` is the selection the fix stored at the end of the first run.

Fallback (`reproducer/run-fallback.sh`, after only): the stored selection of the "after" pair is
changed so that its print preset and the material of tool 5 no longer exist, and the app is
started again. The XL 5T stays selected, and the print preset falls back to the default of the
printer (0.20mm). The stored tool presets were those of the 0.25mm print preset and are not
available with the 0.20mm one, so the tools get the defaults of the 0.20mm print preset. Material
5 gets the default material. One notification names every slot whose stored preset is not
selected:

![missing presets](after/3-missing-presets.png)

## Unit tests

`src/slic3r-shared/test/Slic3r/Biz/Preset/PresetStatePersistenceTests.cpp` (tag
`[PresetStatePersistence]`, 12 test cases) runs the application's preset part several times on
one data folder with the profiles shipped with the application.

- before (`before/unit-tests.txt`, the first 8 test cases): the base commit plus the tests, the
  new file readers and the two new methods of `PresetInteractor` as no-ops (base behaviour). 7 of
  8 test cases fail (11 failed assertions). The one that passes tests only the new file reader.
- review round 1 (`after/round1-mutations.txt`): each round-1 fix reverted on its own. Each fix
  but two makes at least one test case fail. The two exceptions are the exact tool and material
  defaults and the printer preset without print presets: the shipped profiles cannot show them.
- after (`after/unit-tests.txt`): all 12 test cases pass (225 assertions).
- Full test suite on a clean build of the fix: 18 of 18 suites pass (`after/ctest-summary.txt`).

## Run it

Copy `reproducer/` to `evidence-88/` in a checkout with a build in `build/`, then:

    sh evidence-88/run-pair.sh build evidence-88/out
    sh evidence-88/run-fallback.sh build evidence-88/out evidence-88/fallback

It needs Xvfb, openbox, xdotool and dbus-run-session.
