# #248 round 2: symbols outside defs, byte limit, no-op documents

Branch `epic/27-248-svg-use`, head `8ccee5aa7a` (round 1 was `8bb362e41d`, base `3eb457e631`).
Built in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Run 1 (`run1/`), first version of the commit
One new test failed: "SVG uses nested deeper than the limit are not expanded" (chain of 40). Its assumption was wrong. The uses in `<defs>` are expanded in document order, so a chain defined in document order is resolved step by step and is drawn. The test was replaced by "SVG chains of uses longer than the nesting limit terminate", in document and in reverse order, before the push. Everything else passed. The ctest failure is that test only.

## Run 2 (`run2/`), pushed head

| run | result |
|---|---|
| `[SVG]` | 17/17 test cases, 197 assertions |
| `[Emboss]` (`slic3r-shared-tests`) | 36/36, 583 assertions |
| `test_emboss` (`libslic3r_tests`) | 13/13, 67 assertions |
| SVG import tests (FileOpeningInteractor, ArchiveExtraction, ProjectSave) | 39/39, 417 assertions |
| full ctest | 22/22 |
