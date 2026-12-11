G-code post-processor plugin bundles of the command line tests (`CLIPostProcessorTests.cpp`),
loaded with `--plugin-dir`.

- `org.test.cli.marker`: adds a header line and a line after the first layer change with its
  `text`; `on_export` renames the output (`rename`, where `{plate}` is the index of the plate), warns (`warn`) or aborts (`abort`); `spin`
  runs forever (for the time limit).
- `org.test.cli.failing`: always fails.
