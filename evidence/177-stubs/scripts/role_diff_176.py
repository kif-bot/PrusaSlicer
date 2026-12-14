"""Roles and layers of the moves that differ between two G-code files. Usage: role_diff_176.py <base> <head>"""
import sys
from collections import Counter
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare_176 import load, signature  # noqa: E402
b, h = load(sys.argv[1]), load(sys.argv[2])
roles, zs = Counter(), set()
for z in sorted(set(b) | set(h)):
    sb = {signature(m) for m in b.get(z, {"moves": []})["moves"]}
    sh = {signature(m) for m in h.get(z, {"moves": []})["moves"]}
    for s in sb ^ sh:
        roles[s[0]] += 1
        zs.add(z)
print(f"{Path(sys.argv[1]).stem}: layers {' '.join(f'{z:g}' for z in sorted(zs))}; moves that differ by role: " + ', '.join(f'{r} {n}' for r, n in roles.most_common()))
