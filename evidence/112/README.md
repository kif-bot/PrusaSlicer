# #112: "Can't load exactly same font" when editing text (E09)

Checked on fork master `1232c88ca7` (3.0), Linux, Release build, with the project attached to the upstream report
(a text from a 2.9.6 Flatpak whose font is the file `/app/share/PrusaSlicer/fonts/NotoSans-Regular.ttf`,
which does not exist here).

The project opens, the text part is selected in the object list and the text tool opened with its
toolbar button (`master-text-tool.png`): the text is editable, the font list and the styles are
available (font "Sans", style "Regular", preset "NORMAL"), and no error is shown. The 2.9 message does not
exist in 3.0. Not reproducible in 3.0; the same result on the E09 PR head `5b6dc4b128`.
