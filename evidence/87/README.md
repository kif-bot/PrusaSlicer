# #87: file dialogs hide files with upper-case extensions (E04)

GTK file filters are case sensitive, and `App::Wildcards` generated lower-case patterns only
(`*.stl`), so `MODEL.STL` was not listed. Every pattern now also gets its upper-case variant
(`*.stl;*.STL`). The lower-case one stays first because the save dialog uses it as the default
extension.

## Reproducer
`src/slic3r-shared/test/Slic3r/App/WildcardsTests.cpp`, run as `slic3r-shared-tests "[Wildcards]"`.

- before: the base commit 415eddc52e with only this test file added. 3 of 3 test cases fail
  (32 assertions), e.g. `STL files (*.stl)|*.stl` instead of `STL files (*.stl)|*.stl;*.STL`.
- after: PR head, all 3 test cases pass.

![tests](tests-before-after.png)

Full outputs: `before/tests-wildcards.txt`, `after/tests-wildcards.txt`.
