# #601: api.emboss_text reads a dangling font reference

Builds: Linux, Release. The reproducer is the unit test `PluginSystemFontsTests` "Plugin embosses a text": a project plugin runs `api.project:add_object({mesh = api.emboss_text({text = "A"})})`, once with the default font of the application and once with `font = api.get_default_font()`, and the test checks that the object with a nonempty text mesh is added.

## Before: master 69061cd24c with the test of the PR

```
Plugin embosses a text
...............................................................................

PluginSystemFontsTests.cpp:364: FAILED:
  {Unknown expression after the reported line}
due to a fatal error condition:
  id := "default_font"
  SIGSEGV - Segmentation violation signal

test cases: 1 | 1 failed
assertions: 2 | 1 passed | 1 failed
```

## After: the fix (fix/601-emboss-font, 530adeee5a)

- `slic3r-shared-tests "[plugin]"`: All tests passed (123 assertions in 16 test cases).
- `slic3r-shared-tests "[Emboss]"`: All tests passed (364 assertions in 17 test cases).
- ctest: 100% tests passed, 0 tests failed out of 22.
