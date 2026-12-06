"""Prints the centre of the first UI tree node whose props contain the given text."""
import json
import sys

tree = json.load(sys.stdin)
needle = sys.argv[1]
cls = sys.argv[2] if len(sys.argv) > 2 else None

def walk(node):
    if node.get("rect") and needle in json.dumps(node.get("props", {})) and (cls is None or node["class"] == cls):
        x, y, w, h = node["rect"]
        print(int(x + w / 2), int(y + h / 2))
        sys.exit(0)
    for child in node.get("children", []):
        walk(child)

for root in tree["roots"]:
    walk(root)
sys.exit(1)
