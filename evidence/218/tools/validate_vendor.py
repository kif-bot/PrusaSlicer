"""Validate every document of vendor.yaml bundles against specs/presets/vendor-schema.json."""
import json, sys, collections
import yaml, jsonschema

schema_path, *bundles = sys.argv[1:]
schema = json.load(open(schema_path))
validator = jsonschema.Draft202012Validator(schema)
defs = {"vendor": "vendor-def", "printer": "printer-def", "tool": "tool-def",
        "feeder": "feeder-def", "sheet": "sheet-def", "printer_config": "printer-config-template"}
total_bad = 0
for b in bundles:
    counts = collections.Counter(); bad = collections.Counter(); msgs = collections.Counter()
    for doc in yaml.safe_load_all(open(b)):
        if doc is None: continue
        kind = doc.get("kind"); counts[kind] += 1
        sub = dict(schema); sub["$ref"] = "#/$defs/" + defs[kind]; sub.pop("oneOf")
        errs = list(jsonschema.Draft202012Validator(sub).iter_errors(doc))
        if errs:
            bad[kind] += 1
            for e in errs: msgs[(kind, e.message[:150])] += 1
        if not validator.is_valid(doc):
            bad["(top-level oneOf) " + kind] += 1
    print(f"== {b}")
    for k in counts: print(f"  {k}: {counts[k]} documents, {bad[k]} invalid against $defs/{defs[k]}, {bad['(top-level oneOf) '+k]} invalid against the top-level oneOf")
    for (k, m), n in sorted(msgs.items()): print(f"    {k}: {n}x {m}")
    total_bad += sum(bad.values())
sys.exit(1 if total_bad else 0)
