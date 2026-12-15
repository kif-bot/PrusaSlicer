"""Compares the base and head dumps of seq766dump and the corpus runs.
Usage: compare_dumps.py <base out dir> <head out dir>"""
import sys, pathlib, re
base, head = map(pathlib.Path, sys.argv[1:3])
def lines(p):
    return p.read_text().splitlines()
for name in ("polygons.txt", "placements.txt"):
    b, h = lines(base / name), lines(head / name)
    diff = [i for i, (x, y) in enumerate(zip(b, h)) if x != y]
    print(f"{name}: base {len(b)} lines, head {len(h)} lines, differing lines {len(diff) + abs(len(b) - len(h))}")
    for i in diff[:10]:
        print("  base:", b[i][:200]); print("  head:", h[i][:200])
    if name == "polygons.txt":
        # The arrange polygon alone and the solver polygons alone.
        for tag in ("arrange", "solver"):
            def part(l):
                m = re.search(r" %s ([^a-z]*)" % tag, l)
                return m.group(1) if m else None
            d = sum(part(x) != part(y) for x, y in zip(b, h))
            print(f"  {tag} polygon differs for {d} hulls")
cb, ch = base / "corpus", head / "corpus"
nd = 0; vd = []
for f in sorted(cb.iterdir()):
    g = ch / f.name
    if not g.exists():
        print("missing on head:", f.name); nd += 1; continue
    def norm(p):
        t = p.read_text()
        if f.name.endswith(".log"):
            keep = [l for l in t.splitlines() if "crash into" in l or l.startswith("exit ")]
            return "\n".join(keep)
        return t
    if norm(f) != norm(g):
        nd += 1; print("differs:", f.name); print("  base:", norm(f)[:300].replace("\n", " | ")); print("  head:", norm(g)[:300].replace("\n", " | "))
print(f"corpus files compared: {len(list(cb.iterdir()))}, differing: {nd}")
