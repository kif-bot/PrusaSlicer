# #598: Text tool locks its settings for a font file

Builds: Linux, Release, application under Xvfb driven by the test server.
- Before: master 1232c88ca7. The text tool code is the same as on master e508c22b29.
- After: branch `epic/12-file-font`, commit be4f17e0ae.

The project is a 2.x 3MF with a text part whose font is a font file (`font_descriptor_type="file_name"`) and a modifier. It is loaded, the text is selected, the text tool is opened with T, and " edited" is typed into the text field.

| | Before | After |
|---|---|---|
| Text tool | `before-text-tool.png`: font shows the first installed font (C059), style "Not available", text, height, depth and advanced settings disabled | `after-edited.png`: font shows the name stored in the project (NORMAL), style "Regular", every setting enabled |
| Typing into the text field | nothing is entered, the text stays "Text" | the text becomes "Text edited" in the field, in the object list and in the 3D view |

Unit tests (`slic3r-shared-tests "[Emboss]"`, new `TextDialogTests.cpp`) on the after build: 61 assertions in 5 test cases passed. A font that cannot be opened stays locked ("Text dialog locks a text whose font can not be opened").

PNG metadata chunks were removed from the screenshots.
