# PR #596 review round 1: tests at head `e237fc4146`

Linux, Release. Full ctest, slic3r-shared-wx-tests (25 assertions in 5 test cases: rebuild, cache reuse, new style in a listed family, font set signature, cache of version 1) and the plugin font tests (startup, uninstalled default font, no font, plugin run without and with font use).

```text
Filters: [fonts]
RNG seed: 1510489259
All tests passed (19 assertions in 4 test cases)


 1/20 Test  #3: slic3r-biz-algorithms-tests ........   Passed    4.02 sec
 2/20 Test #18: libslic3r_tests ....................   Passed    2.17 sec
 3/20 Test #15: slic3r-app-desktop-tests ...........   Passed    0.11 sec
 4/20 Test #13: slic3r-platform-tests ..............   Passed    0.09 sec
 5/20 Test  #9: slic3r-biz-arrange-tests ...........   Passed    0.07 sec
 6/20 Test #16: slic3r-shared-wx-tests .............   Passed    0.15 sec
 7/20 Test  #2: slic3r-domain-tests ................   Passed    0.02 sec
 8/20 Test  #5: slic3r-biz-crypto-tests ............   Passed    0.03 sec
 9/20 Test  #1: slic3r-base-tests ..................   Passed    0.00 sec
10/20 Test  #6: slic3r-biz-parser-tests ............   Passed    0.00 sec
11/20 Test  #7: libpgcode-tests ....................   Passed    0.00 sec
12/20 Test  #4: slic3r-biz-cgal-algorithms-tests ...   Passed    0.01 sec
13/20 Test #17: thumbnails_tests ...................   Passed    0.00 sec
14/20 Test #10: slic3r-biz-lua-tests ...............   Passed    8.65 sec
15/20 Test #20: sla_print_tests ....................   Passed   12.53 sec
16/20 Test #12: slic3r-app-launcher-tests ..........   Passed   12.88 sec
17/20 Test  #8: libseqarrange_tests ................   Passed   22.76 sec
18/20 Test #19: fff_print_tests ....................   Passed   92.23 sec
19/20 Test #14: slic3r-shared-tests ................   Passed  186.01 sec
20/20 Test #11: slic3r-app-cli-tests ...............   Passed  272.83 sec
100% tests passed, 0 tests failed out of 20
slic3r-shared-wx-tests: All tests passed (25 assertions in 5 test cases)
```
