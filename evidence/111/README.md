# #111: installed font not offered by the text tool (E09)

Before: fork master `1232c88ca7` with the tests of the PR. After: PR head `5b6dc4b128` (branch `epic/9-font-list`).

The font list did not follow font changes reliably: after a change in a running session the list kept
the old fonts and was corrupted, and on Windows a broken cache could keep an empty list, or a list
without the new fonts, until the cache file was deleted (the workaround in the report).

`slic3r-shared-wx-tests` "Font list follows the fonts installed while the application runs": before,
`std::bad_alloc` on the listing after the change; after, uninstalled fonts disappear and installed
fonts appear (`*/slic3r-shared-wx-tests.txt`).

macOS 12 itself was not tested; the change is in the platform independent font list code. Label
`needs-print-test`.
