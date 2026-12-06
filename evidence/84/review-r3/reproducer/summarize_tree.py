"""Prints the texts of the UI tree dumped by GET /tree that name the opened files."""
import json, sys

try:
    with open(sys.argv[1]) as f:
        tree = json.load(f)
except (OSError, ValueError):
    print("no UI tree (the test server did not answer)")
    sys.exit(0)

texts = []
def walk(node):
    if isinstance(node, dict):
        for key, value in node.items():
            if isinstance(value, str) and any(k in value.lower() for k in ("cube", "boxed", "project", "untitled", "print.gcode", "opened", "supported", "exist", "alpha", "beta", "first", "second", "receiver", "part", "draft")):
                texts.append(f"{key}: {value}")
            else:
                walk(value)
    elif isinstance(node, list):
        for item in node:
            walk(item)
walk(tree)
print("tree texts naming the files:")
for t in dict.fromkeys(texts):
    print("  " + t)
