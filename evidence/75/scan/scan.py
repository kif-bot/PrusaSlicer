import json, sys, os, yaml, glob, collections
schema = json.load(open(sys.argv[1]))
root = sys.argv[2]
enums = {}
for box in schema.values():
    for it in box["items"] + box["overrides"]:
        if "enum_values" in it:
            enums.setdefault(it["name"], set()).update(it["enum_values"])
def walk_values(node, out):
    if isinstance(node, dict):
        for k, v in node.items():
            if k == "values" and isinstance(v, dict):
                out.append(v)
            else:
                walk_values(v, out)
    elif isinstance(node, list):
        for x in node:
            walk_values(x, out)
bad = collections.defaultdict(set)
for ver in sorted(os.listdir(root), key=lambda s: [int(x) for x in s.split(".")]):
    for f in glob.glob(os.path.join(root, ver, "*.yaml")):
        try:
            docs = list(yaml.safe_load_all(open(f)))
        except Exception as e:
            continue
        vals = []
        walk_values(docs, vals)
        for v in vals:
            for k, x in v.items():
                if k in enums:
                    xs = x if isinstance(x, list) else [x]
                    for y in xs:
                        if not isinstance(y, str) or y not in enums[k]:
                            bad[(k, repr(y))].add(ver)
for (k, y), vers in sorted(bad.items()):
    vs = sorted(vers, key=lambda s: [int(x) for x in s.split(".")])
    print(f"{k} = {y}: versions {vs[0]}..{vs[-1]} ({len(vs)})")
