# #138: Long bridge lines on one internal layer

Triage on master `01f85b6718`, with the corpus of `../e15-corpus/` (`i138-part`, `i138-part3.0.0-alpha11`).

- 2.9.7, `i138-part` (the project of the report), layer 66 (z 9.95): the bridge infill under the solid layers at the end of the part has anchors running along the part, down to its other end.
- 3.0 before E15 (`9aad4e85e6`), the 3.0 project, z 9.8: the same long lines (1216 mm of bridge infill on the layer).
- Master: only the bridge strip at the end of the part with short anchors (382 mm). The change comes with #685 (`d77966b7fb`, bridge over gyroid infill crosses its waves): the corpus runs before and after it show 1216 and 382 mm.

`sheets/layer-66.png`: 2.9.7, 3.0 before E15, master (left to right).
