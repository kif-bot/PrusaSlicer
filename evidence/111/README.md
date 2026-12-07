# #111: installed font not offered by the text tool (E09)

Before: fork master `1232c88ca7` with the tests of the PR. After: PR head `5b6dc4b128`, review round 1 head `e237fc4146` (branch `epic/9-font-list`).

The font list did not follow font changes reliably: after a change in a running session the list kept
the old fonts and was corrupted, and on Windows a broken cache could keep an empty list, or a list
without the new fonts, until the cache file was deleted (the workaround in the report).

`slic3r-shared-wx-tests` "Font list follows the fonts installed while the application runs": before,
`std::bad_alloc` on the listing after the change; after, uninstalled fonts disappear and installed
fonts appear (`*/slic3r-shared-wx-tests.txt`).

What the test verifies: the platform independent rebuild of the font list when the OS reports other
font families, and (after review round 1) that the persistent cache is validated again when the set of
installed font faces changes, including a new style of a family that was already listed.

What it does not verify: the macOS side. The test injects the family names on Linux; it does not
exercise Font Book, the discovery of a newly installed font by the GUI toolkit on macOS, the CoreText
path lookup, or fonts sharing a collection file with another face. A font that the toolkit never
reports, or that shares a file with another face, can still be missing on macOS. The original macOS
cause of the report is therefore not confirmed; the fix is by analysis. Label `needs-print-test`.
