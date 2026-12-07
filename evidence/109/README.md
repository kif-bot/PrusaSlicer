# #109: crash and empty font list after a font is installed (E09)

Before: fork master `1232c88ca7` with the tests of the PR. After: PR head `5b6dc4b128`, review round 1 head `e237fc4146` (branch `epic/9-font-list`).
Linux, Release build.

## Font list after a font change while the application runs

`slic3r-shared-wx-tests` "Font list follows the fonts installed while the application runs" lists the
fonts shipped in `resources/fonts` ("Inter", "Noto Sans"), uninstalls "Noto Sans" and installs it again.
Before, the listing after the change throws `std::bad_alloc`: the new fonts were appended to the old list
and the extension read the face names past the end of the shorter list (undefined behaviour, a crash in
the application). After, the list follows the changes (`*/slic3r-shared-wx-tests.txt`).

## Windows: empty font list kept in the cache

On Windows the second extension of the font list in a session used a deleted device context and dropped
every font; the empty list was stored in the cache and shown on every later start. Fixed by analysis
(Windows only), not reproduced here: label `needs-print-test`.

## Fallback font

`tools/text-tool.sh` starts the application with no installed font at all (private fontconfig
configuration with an empty font directory), presses T on the empty bed to create a text and takes a
screenshot. Before, the text tool has no preset: the fallback font shipped with the application was
looked up in the user profile and could not be opened (`before/text-tool-no-installed-fonts.png`).
After, the preset "Default font" uses `resources/fonts/NotoSans-Regular.ttf` and the text object is
created with it: the embossed text is on the bed and in the object list
(`after/text-tool-no-installed-fonts.png`). The boxes in the left bar are GUI labels without any
installed font, not part of the fix.

What this does not show: the text tool still shows the style "Not available" and disables the other
settings, because it treats a font given by a file path as unknown. That is pre-existing and tracked
in #598; the fix here only makes the shipped font usable for creating the text.
