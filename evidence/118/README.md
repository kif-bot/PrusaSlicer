# #118

See [evidence/12](../12/README.md). The unit test "Clearing the glyph cache keeps the glyphs of a running text job" fails before the fix (`0 == 4`) and passes after it. The reported workflow (toggling "Use surface" and "Per glyph" on a text modifier above a ring) is not reproduced, so the issue stays open.
