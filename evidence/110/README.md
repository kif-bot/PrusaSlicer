# #110: slow startup with many installed fonts (E09)

Before: fork master `1232c88ca7` with the tests of the PR. After: PR head `5b6dc4b128` (branch `epic/9-font-list`).
Linux, Release build, application headless under Xvfb.

## Startup time with 1000 extra font families

`tools/make_fonts.py` generates 1000 small font families (Regular and Bold, subsets of the Noto Sans
fonts shipped in `resources/fonts`, renamed "Generated Family NNNN"). `tools/startup-time.sh` adds
them to the system fonts through a private fontconfig configuration (1014 families in total), then starts
the application three times with the same fresh profile and measures the time from the launch until the
in-app test server reports `ready: true`.

| run | before (`before/startup-time.txt`) | after (`after/startup-time.txt`) |
|---|---|---|
| 1 (no font cache yet) | 9.6 s | 1.5 s |
| 2 | 9.0 s | 1.0 s |
| 3 | 8.7 s | 0.9 s |

Before, every start validated and extended all installed fonts: the plugin system listed them while the
main window was created, and the font cache was never read back. After, no font is listed at startup;
the fonts are listed when the text tool (or a plugin with a font parameter) needs them, and an unchanged
font list is read from the cache.

## Tests

- `slic3r-shared-wx-tests` "Font list of unchanged fonts is read from the cache": before, the cache is
  written again on each start (both enumeration orders), after it is reused (`*/slic3r-shared-wx-tests.txt`).
- `slic3r-shared-tests` "Plugin system does not list the installed fonts at startup": before 2 font
  listings, after none (`*/slic3r-shared-tests-fonts.txt`).
