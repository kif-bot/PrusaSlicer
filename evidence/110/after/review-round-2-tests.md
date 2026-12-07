# Review round 2: test results (head 2c4102df8f, Linux, Release)

```
slic3r-shared-wx-tests (xvfb):
All tests passed (26 assertions in 6 test cases)

slic3r-shared-tests "[fonts]":
All tests passed (26 assertions in 4 test cases)

ctest -j8:
100% tests passed, 0 tests failed out of 20
```

New and changed tests:
- `Font rejected before is validated again after a font change` (FontManagerTests.cpp): a cached rejection is dropped when the list is rebuilt.
- `Plugin dialog selects an installed font when the font it names is uninstalled`, section "value of the last run, installed default of the plugin": the font named by the plugin is preferred to the default font.
- `Plugin system lists the installed fonts only for a plugin that uses them`: the script that uses a font runs to its end and adds an object (`object_count() == 1`).
