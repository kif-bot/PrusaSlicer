# #705: a 2.x printer whose nozzle its printer model does not offer

Fix: PR branch `epic/8-705-legacy-unknown-nozzle`, commit `673ad39e3f`, on master `a37dad5526`. Linux, Release build.

## Before (master)
`before-cli-test.txt`: the CLI reproducer, run on master without the fix. It loads the 2.9.7 MK4S configuration of the test data, followed by a user printer based on the MINI 0.25 variant with a 0.2 mm nozzle (`printer_model = MINI`, `printer_variant = 0.25`, `nozzle_diameter = 0.2`). The process aborts (SIGABRT) while naming the printer configuration.

That run used the first version of the test, which expected the slice to succeed. The configuration is the same; the final test expects the refusal. The project of #233 aborts the same way on master (exit code 134, see #705).

## After (fix)
- `after-project-233.txt`: the project attached to #233, run as `--export-gcode project-233.3mf`. It is refused with "The printer model has no 0.2 mm nozzle (extruder 1)." and exit code 1, instead of aborting.
- `after-cli-tests.txt`: all `[legacy_config]` CLI tests pass, including "CLI refuses a PrusaSlicer 2.x printer whose nozzle its model does not offer".

Why refuse instead of importing: PrusaSlicer 3.0 has the tools of the vendor profiles only. A tool made for an unknown nozzle has no definition, and a printer configuration with it cannot be used further on. Loading such a project still failed after the naming was made to work.
