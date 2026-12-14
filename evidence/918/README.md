# #918 Printer favorite star per printer configuration

Branch `epic/24-918-printer-favorite-star`, head `e31240e5d1` (master `3eb457e631` merged in).
Built in the build directory `build` (Linux, incremental build, `-j8`; `ctest -j4`).
`scripts/touch.txt` lists the files touched before the build: those that differ between the
previous build of the same tree (`622adf4ec6`) and this head.

## Tests (`tests/`)
| Run | Result |
|---|---|
| `[PrinterFavoriteStar]` (new) | passed, 36 assertions in 1 test case |
| `[FavoritePrinterConfig]` | passed, 180 assertions in 11 test cases |
| `[DeleteUserPreset]` | passed, 267 assertions in 13 test cases |
| `AppSettingsAdvanced*` | passed, 88 assertions in 14 test cases |
| `[PresetInteractor]` | passed, 4738 assertions in 34 test cases |
| `[AppConfig][Persistence]` | passed, 326 assertions in 19 test cases |
| full ctest | 22/22 passed |

The new test does not compile on the base (`961ab15aa0`, the #227 head), because
`PresetInteractor::printer_favorite_of()` and the star functions are new. The "before" of the GUI
is the printer list of the #227 evidence, which has no star:
`evidence/227/gui/2-printer-list.png` (evidence commit `431e1ec5e4`).

## GUI (`gui/`)
The desktop application runs under Xvfb, driven through its test server (`scripts/gui/`,
`python3 -B`). The welcome wizard (offline) sets up a CORE One INDX 8T and an INDX 4T, then the
sidebar printer card opens the printer list. The stars are clicked by their object name,
`PrinterFavoriteStar_*`. The list stays open while they are clicked.

| Screenshot | What it shows |
|---|---|
| `1-wizard-stars-both.png` | after the wizard: both printers starred, as the wizard makes each a favorite |
| `2-4t-unstarred-8t-stays.png` | the 4T star clicked: the 4T is unstarred (tooltip "Add this printer configuration to favorites"), the 8T stays starred |
| `3-none-starred.png` | the 8T star clicked: neither is starred |
| `4-8t-starred-4t-not.png` | the 8T star clicked again: the 8T is starred (tooltip "Remove this printer configuration from favorites"), the 4T is not |
| `5-8t-unstarred.png` | unstarred again: neither is starred |
| `6-8t-starred-before-exit.png` | the 8T starred once more, then the application exits (Ctrl+Q) |
| `7-after-restart.png` | the application starts again with the same settings: the 8T is starred, the 4T is not |

`1-after-clicks-favorites.txt` and `2-after-restart-favorites.txt` are the printer favorites in
the settings file after each run. Both hold the printer preset `8gQ0vRqlQQ++NPeD9RwmhQ` (CORE
One INDX) with the 8T configuration only, whose id is listed with template `c1indx-8t` in the
same files. `drive-summary.txt` lists the clicks.

Not covered headless: Connect printers (no account offline), and a printer whose
configuration matches none of the bundle (it has no star; covered by the unit test).
