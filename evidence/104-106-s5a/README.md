# #104, #106: File > Export > Export Config writes the `--save` JSON (E08 slice S5a)

Head: `abfc30b759530d3b14e1b4f581d9e81f6902ceb5` (branch `epic/8-s5a-export-config`), on master
`a350bbf82a`. The runs below were made on the build of `b758b31279`, which differs from the head only
by clang-format of the new lines (line breaks and `// namespace` comments); the head was built again
and its tests pass. Owner decision Q1 of E08: PrusaSlicer 3.0 exports JSON only; the desktop Export Config
writes the file of `--save`, which `--load` reads. There is no INI export.

The desktop application runs headless (Xvfb, software OpenGL) with the GUI test server. The scripts
are in `inputs/`: `run.sh` starts the application with a new profile, `gui.py` drives it through the
test server, `export.py` is the scenario and `job.sh` runs it and compares the files with
`compare.py`. The save dialog is answered by the test dialog manager. The files are written under
`/tmp/s5a-export`. The application starts with its default project: one Prusa CORE One & One+ 0.4 HF
printer with "0.20mm BALANCED @COREONE 0.4HF" and Prusament PLA.

## Before (master `a350bbf82a`)

- `before/file-export-menu.png`, `before/menu-items.txt`: File > Export has only the three G-code
  items. There is no "Export Config..." and nothing has Ctrl+E.
- `before/help-save.png` (`.txt`): `--save ABCD  Save configuration to the specified file.`

![before](before/file-export-menu.png)

## After

- `after/01-file-export-menu.png`, `after/menu-items.txt`: File > Export > "Export Config..." (Ctrl+E,
  as in PrusaSlicer 2.9), below a separator after the G-code items.
- `after/02-exported-notification.png`: Export Config... into `/tmp/s5a-export/exported.json`: the
  notification "Configuration exported" with the file. `after/02-dialogs.json`: the save dialog the
  application asked for: title "Save configuration as:", answered with the file.
- `after/03-error-notification.png`: Export Config... into a folder which does not exist: the error
  notification "Export failed: The configuration could not be written to
  /tmp/s5a-export/missing-folder/config.json: No such file or directory". No file is written.
- `after/04-ctrl-e.txt`: Ctrl+E (a key event through the test server) opens the same dialog and
  writes `exported-ctrl-e.json`, byte for byte the same as `exported.json`.
- `after/help-save.png` (`.txt`): the new help of `--save`, as of the r1 head (it names the virtual
  extruders and says that `--output` is written instead of FILE).

![menu](after/01-file-export-menu.png)
![exported](after/02-exported-notification.png)
![error](after/03-error-notification.png)
![help before](before/help-save.png)
![help after](after/help-save.png)

### The exported file and `--save`

`after/diff.txt` (made by `compare.py`; the `set -x` trace lines of `job.sh` are removed):

- `exported.json` (desktop, Export Config) against `cli-save.json`, written by
  `prusa-slicer --printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm BALANCED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --save cli-save.json`:
  the only difference is `preset/hw_config/config_id`, the id of the printer configuration, which
  every run generates anew. With that id replaced, the two files are byte for byte the same.
- `exported.json` against `cli-load-save.json`, written by
  `prusa-slicer --load exported.json --save cli-load-save.json`: again only `config_id` differs, so
  `--load` reads the exported file back as the same configuration.

## Tests

- `tests/base-print-mode-test.txt`: `CLIConfigFileTests` "--save keeps a print mode of a loaded
  configuration for --load", run on master `a350bbf82a` with only this test added: it fails, the
  print mode (vase mode) is saved without its "name" and "overrides", so `--load` drops it. It
  passes on the head.
- `tests/head-targeted.txt`: the new and the existing `--save` tests on the head.
- `tests/ctest-head-summary.txt`: the full ctest of the head `abfc30b759`: 22/22 passed.

The other new tests (`ConfigFileTests`, `ConfigExportTests`, `CLIConfigFileTests` "Export Config
writes the file --save writes" and "--load of an exported configuration gives the same
configuration") use functions that do not exist on master. `ReadCLITests` "--help tells what --save
writes" checks phrases that the help of master does not have (`before/help-save.txt`).

## Review round r1 (head `30a0fb3cbf45c88db81cd2b562fcd015a56698dc`)

- The configuration file now keeps the virtual extruders of the printer under `virtual_extruders`
  (the key and form of a 3MF project), and `--load` reads them.
  `tests/r1-base-virtual-extruders-test.txt`: `CLIConfigFileTests` "--save keeps the virtual
  extruders of a loaded configuration for --load", run on master `a350bbf82a` with only this test
  added: it fails, the file saved after `--load` has no `virtual_extruders`. It passes on the head,
  as do "--load of an exported configuration keeps the virtual extruders and print modes" (a real
  multi-tool profile with a blend and a print mode overriding a value of the second slot, Export
  Config, `--load`, `--save`) and the new `ConfigFileTests`.
- `tests/r1-master-save-keys.txt`: `--save` of master without a print mode writes only the five
  settings keys in `configuration`. It never wrote empty `macro_overrides` or `macro_slot_overrides`
  keys, so the output of a configuration without a print mode is unchanged by this branch.
- `after/help-save.png` (`.txt`) are replaced by the help of the r1 head.
- `tests/r1-ctest-head-summary.txt`: the full ctest of the r1 head: 22/22 passed.

The GUI screenshots above are of the r0 build. The r1 changes do not change what they show: the
default printer has no virtual extruders, so its exported file is the same.

