# #218: the vendor `features` field is required by the loader but not by the schema

Fixed on branch `epic/24-218-vendor-features-optional`, based on master `23fb0871a5`:
- `d72d2db9e3` "Preset: Load a vendor bundle without a features field";
- `f9e67afb4c` "Preset: Align the vendor schema with what the loader requires";
- `fd21e30947` "Preset: Keep the tools of a printer config required in the vendor schema" (review
  round 1, see below).

## Reproducer

Catch2 test "Load HW Config of a vendor without features" in
`src/slic3r-shared/test/Slic3r/Biz/Preset/IO/HwConfigDefLoaderTests.cpp`, run as
`slic3r-shared-tests "Load HW Config of a vendor without features"`. It loads
`src/slic3r-shared/test/data/presets/hw-config-vendor-without-features.yaml`: a vendor document
without `features:`, one printer, one tool, one sheet and one printer config using the tool (the
tool was added in review round 1). It does that with both
`HwConfigLoader::load` (used when the vendor is loaded) and `HwConfigLoader::load_info_only`
(used when a downloaded vendor is installed), and expects empty feature groups.

## Results

- `before/reproducer.txt`: the head with only the loader change reverted, i.e. the base commit
  plus the test. Both sections fail with `Required field 'features' not found`, the error from the
  report.
- `after/reproducer.txt`: the head. Both sections pass.
- `after/preset-tests.txt`: all `[preset]` tests on the head pass.
- `after/ctest-summary.txt`: the full test suite on `f9e67afb4c`.
- `round1/`: the same runs on `fd21e30947` (reproducer, `[preset]` tests, full ctest summary).
- `before/schema-validation.txt`, `after/schema-validation.txt`: every document of both shipped
  vendor bundles and of the test bundle (as on the head), validated against
  `specs/presets/vendor-schema.json` of the base and of the head (JSON Schema draft 2020-12). The
  script is `tools/validate_vendor.py`, run as
  `python3 -B tools/validate_vendor.py SCHEMA --negative BUNDLE...` with the `jsonschema` and
  `PyYAML` packages, because the test dependencies have no JSON Schema validator. It first checks
  that the schema itself is valid. With `--negative` it also checks 11 hand-written documents, each
  lacking only the field it is about, that the schema must accept or reject.
  - Base schema: the shipped FFF vendor document fails (`printer_families` and `deprecated_ids` are
    not allowed), the two shipped SLA printer configs fail (`sheet` is required), and so does the
    test bundle, which the loader accepts. 8 of the 11 hand-written cases come out wrong.
  - Head schema: every document passes, and all 11 cases come out as expected.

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
| printer_config | id, name, printer (the evaluator needs at least one tool) | kind, id, printer, name, tools, sheet | kind, id, printer, name, tools (at least one) |
| printer_config feeder entry | feeder, address | (none) | feeder, address |
| printer_config tool entry | tool | tool | unchanged |

The vendor document now also lists `printer_families`, `deprecated_ids` (printer, tool, feeder)
and the `sheet` and `presets` feature groups, with the loader's types.

`tools` is optional for the loader (it defaults to an empty list), but
`HwConfigEvaluator::create_printer_config()` asserts one tool, or one per tool slot. So the schema
keeps `tools` required, with at least one entry. Dropping it in `f9e67afb4c` was a mistake found in
review round 1 and corrected in `fd21e30947`.

## Review round 1

- The schema requires `tools` (at least one) on a printer config again.
- The test bundle got a tool, listed in its printer config, so it is a minimal complete bundle.
  The test also checks that the tool is loaded.
- The validator checks the schema itself, reports unknown document kinds and has the hand-written
  cases (`--negative`).

Left as they are (follow-up #881, and #880 for the silent skip of a vendor that fails to load):
- feeder: the schema and the shipped bundle use `feeder_type`, but the loader reads `type`, so
  `feeder_type` is ignored and every feeder is an MMU (the default). Which name is right is a
  decision.
- `technology`: the schema allows only `FFF` and `SLA`, the loader ignores case.
- `deprecated_ids.sheet` exists in the domain model, but the loader does not read it.
