"""Validate vendor bundles against specs/presets/vendor-schema.json (JSON Schema draft 2020-12).

Usage: python3 -B validate_vendor.py SCHEMA [--negative] BUNDLE...

Every document is validated against the `$defs` entry of its kind and against the top-level
`oneOf`. With --negative, a set of hand-written documents is checked too: each must be accepted
or rejected as stated. Exit code 1 if any bundle document is invalid or any expectation fails.
"""
import collections
import json
import sys

import jsonschema
import yaml

DEFS = {"vendor": "vendor-def", "printer": "printer-def", "tool": "tool-def",
        "feeder": "feeder-def", "sheet": "sheet-def", "printer_config": "printer-config-template"}

# Each case lacks only the field it is about; the other fields satisfy the base and the head schema.
PRINTER = {"kind": "printer", "technology": "FFF", "id": "P", "name": "P", "tool_count": 1,
           "model": {"model": "P", "base_model": "P"}}
PRINTER_CONFIG = {"kind": "printer_config", "id": "c", "name": "C", "printer": "P", "sheet": "s",
                  "tools": [{"tool": "t"}]}
CASES = [
    # (expected valid, description, document)
    (True, "vendor without features",
     {"kind": "vendor", "id": "v", "name": "V", "version": "1.0.0"}),
    (False, "vendor without version",
     {"kind": "vendor", "id": "v", "name": "V"}),
    (True, "printer without tool_count",
     {k: v for k, v in PRINTER.items() if k != "tool_count"}),
    (False, "printer without id",
     {k: v for k, v in PRINTER.items() if k != "id"}),
    (False, "tool without technology",
     {"kind": "tool", "id": "t", "name": "T"}),
    (False, "feeder without model",
     {"kind": "feeder", "technology": "FFF", "id": "f", "name": "F", "slot_count": 5}),
    (True, "feeder with model",
     {"kind": "feeder", "technology": "FFF", "id": "f", "name": "F", "slot_count": 5,
      "model": {"model": "F", "base_model": "F"}}),
    (True, "printer_config without sheet",
     {k: v for k, v in PRINTER_CONFIG.items() if k != "sheet"}),
    (False, "printer_config without tools",
     {k: v for k, v in PRINTER_CONFIG.items() if k != "tools"}),
    (False, "printer_config with an empty tool list",
     dict(PRINTER_CONFIG, tools=[])),
    (False, "printer_config feeder entry without address",
     dict(PRINTER_CONFIG, feeders=[{"feeder": "f"}])),
]


def kind_schema(schema, kind):
    sub = {k: v for k, v in schema.items() if k != "oneOf"}
    sub["$ref"] = "#/$defs/" + DEFS[kind]
    return jsonschema.Draft202012Validator(sub)


def main(argv):
    schema_path, *rest = argv
    negative = "--negative" in rest
    bundles = [a for a in rest if a != "--negative"]
    schema = json.load(open(schema_path))
    jsonschema.Draft202012Validator.check_schema(schema)
    print("schema: valid JSON Schema draft 2020-12")
    top = jsonschema.Draft202012Validator(schema)
    failures = 0
    for b in bundles:
        counts = collections.Counter(); bad = collections.Counter(); top_bad = collections.Counter()
        msgs = collections.Counter()
        for doc in yaml.safe_load_all(open(b)):
            if doc is None:
                continue
            kind = doc.get("kind")
            counts[kind] += 1
            if kind not in DEFS:
                bad[kind] += 1
                msgs[(kind, "unknown document kind")] += 1
                continue
            errs = list(kind_schema(schema, kind).iter_errors(doc))
            if errs:
                bad[kind] += 1
                for e in errs:
                    msgs[(kind, e.message[:150])] += 1
            if not top.is_valid(doc):
                top_bad[kind] += 1
        print(f"== {b}")
        for k in counts:
            print(f"  {k}: {counts[k]} documents, {bad[k]} invalid against $defs/{DEFS.get(k)},"
                  f" {top_bad[k]} invalid against the top-level oneOf")
        for (k, m), n in sorted(msgs.items()):
            print(f"    {k}: {n}x {m}")
        failures += sum(bad.values()) + sum(top_bad.values())
    if negative:
        print("== hand-written cases")
        for expected, what, doc in CASES:
            valid = kind_schema(schema, doc["kind"]).is_valid(doc) and top.is_valid(doc)
            ok = valid == expected
            failures += 0 if ok else 1
            print(f"  {'ok  ' if ok else 'FAIL'} {what}: {'accepted' if valid else 'rejected'}"
                  f" (expected {'accepted' if expected else 'rejected'})")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
