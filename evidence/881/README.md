# #881 (item 1): the preset loader ignores the `feeder_type` key of feeder documents

Fix: branch `epic/24-881-feeder-type-key`, commit `42eba281f7` "Preset: Read the feeder type from
the key the bundles use", on master `bed1d7bd2c`.

The vendor bundles and the vendor schema name the feeder type `feeder_type`; the loader read only
`type` and defaulted to MMU, so a bundle's `feeder_type` was ignored. The head reads
`feeder_type`, with `type` as a fallback; `feeder_type` wins when both are present.

## Reproducer

Catch2 test "Load the feeder type from the key of the vendor schema"
(`src/slic3r-shared/test/Slic3r/Biz/Preset/IO/HwConfigDefLoaderTests.cpp`) with the inputs
`hw-config-feeder-type.yaml` and `hw-config-feeder-type-invalid.yaml` (copies here).

| run | loader | result | log |
|---|---|---|---|
| before | master `HwConfigLoader.cpp` (`bed1d7bd2c`), new test | FAILED: the `feeder_type` feeder and the both-keys feeder load as MMU (`1 == 0`); `feeder_type: conveyor` loads without an error | [test-base.log](test-base.log) |
| after | head | passed (7 assertions) | [test-head.log](test-head.log) |
| after | head, `[preset]` tag | passed (5305 assertions in 48 test cases) | [test-preset.log](test-preset.log) |
| after | head, full ctest | 22/22 passed | [ctest.log](ctest.log) |

The `type` key alone (legacy) and no key (implicit MMU) load correctly before and after.

Both runs used one Release build: the base run swapped in master's `HwConfigLoader.cpp`, the head
run restored the branch version; the test sources were the same in both.
