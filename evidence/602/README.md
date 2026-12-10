# #602: The name of a font is a write-only property in scripts

Builds: Linux, Release. The reproducer is the unit test `PluginSystemFontsTests` "Plugin reads the name of a font": a project plugin asserts that `api.get_default_font().name`, `api.fonts()[1].name` and `api.get_font("Default").name` are "Default font", then adds an object. A failed read stops the script, so the object is missing.

## Before: the #601 head 530adeee5a (master 69061cd24c + #601) with the test of the PR

```
PluginSystemFontsTests.cpp:390: FAILED:
  CHECK( object_count() == 1 )
with expansion:
  0 == 1

test cases: 1 | 1 failed
assertions: 2 | 1 passed | 1 failed
```

## After: the fix (fix/602-font-name, 1ed5c43efb)

- `slic3r-shared-tests "[plugin]"`: All tests passed (125 assertions in 17 test cases).
- ctest: 100% tests passed, 0 tests failed out of 22.
