# #218: the vendor `features` field is required by the loader but not by the schema

Fixed on branch `epic/24-218-vendor-features-optional`, based on master `23fb0871a5`:
- `d72d2db9e3` "Preset: Load a vendor bundle without a features field";
- `f9e67afb4c` "Preset: Align the vendor schema with what the loader requires".

## Reproducer

Catch2 test "Load HW Config of a vendor without features" in
`src/slic3r-shared/test/Slic3r/Biz/Preset/IO/HwConfigDefLoaderTests.cpp`, run as
`slic3r-shared-tests "Load HW Config of a vendor without features"`. It loads
`src/slic3r-shared/test/data/presets/hw-config-vendor-without-features.yaml`: a vendor document
without `features:`, one printer, one sheet and one printer config. It does that with both
`HwConfigLoader::load` (used when the vendor is loaded) and `HwConfigLoader::load_info_only`
(used when a downloaded vendor is installed), and expects empty feature groups.

## Results

- `before/reproducer.txt`: the head with only the loader change reverted, i.e. the base commit
  plus the test. Both sections fail with `Required field 'features' not found`, the error from the
  report.
- `after/reproducer.txt`: the head. Both sections pass.
- `after/preset-tests.txt`: all `[preset]` tests on the head pass.
- `after/ctest-summary.txt`: the full test suite on the head.
- `before/schema-validation.txt`, `after/schema-validation.txt`: every document of both shipped
  vendor bundles and of the new test bundle, validated against `specs/presets/vendor-schema.json`
  of the base and of the head (JSON Schema draft 2020-12). The script is `tools/validate_vendor.py`,
  run as `python3 -B tools/validate_vendor.py SCHEMA BUNDLE...` with the `jsonschema` and `PyYAML`
  packages, because the test dependencies have no JSON Schema validator. With the base schema the
  shipped FFF vendor document fails (`printer_families` and `deprecated_ids` are not allowed), the
  two shipped SLA printer configs fail (`sheet` is required), and so does the test bundle that the
  loader accepts. With the head schema every document passes.

## Loader vs schema, per document kind

Required by the loader = a field without an implicit value in `HwConfigLoader.cpp` whose type is
not `std::optional`.

| Kind | Loader requires | Schema `required` before | Schema `required` after |
|---|---|---|---|
| vendor | id, name, version | (none) | kind, id, name, version |
| printer | id, name, model, technology | kind, name, model, tool_count, technology | kind, id, name, model, technology |
| tool | id, name, technology | kind, name, id | kind, id, name, technology |
| feeder | id, name, model, technology, slot_count | kind, name, id, slot_count | kind, id, name, model, technology, slot_count |
| sheet | id, name, type | kind, name, id, type | unchanged |
| printer_config | id, name, printer | kind, id, printer, name, tools, sheet | kind, id, printer, name |
| printer_config feeder entry | feeder, address | (none) | feeder, address |
| printer_config tool entry | tool | tool | unchanged |

The vendor document now also lists `printer_families`, `deprecated_ids` (printer, tool, feeder)
and the `sheet` and `presets` feature groups, with the loader's types.

Left as they are (follow-up candidates):
- feeder: the schema and the shipped bundle use `feeder_type`, but the loader reads `type`, so
  `feeder_type` is ignored and every feeder is an MMU (the default). Which name is right is a
  decision.
- `technology`: the schema allows only `FFF` and `SLA`, the loader ignores case.
- `deprecated_ids.sheet` exists in the domain model, but the loader does not read it.
