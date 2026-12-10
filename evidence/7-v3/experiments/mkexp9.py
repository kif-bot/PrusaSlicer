# Margin scan on b-nocfg: (a) vertices rounded to 5 decimals, nothing else;
# (b) the base moved along +X/+Y (away from the tree) or -X/-Y (towards it) by d mm.
import sys, re, zipfile
src = zipfile.ZipFile(sys.argv[1]); m = src.read("3D/3dmodel.model").decode()
def out(name, d):
    with zipfile.ZipFile(name + ".3mf", "w", zipfile.ZIP_DEFLATED) as z:
        for n in src.namelist(): z.writestr(n, d if n == "3D/3dmodel.model" else src.read(n))
    print(name)
out("bs-round", re.sub(r'(x|y|z)="([-0-9.e+]+)"', lambda g: f'{g.group(1)}="{float(g.group(2)):.5f}"', m))
item = '<item objectid="3" transform="1 0 0 0 1 0 0 0 1 181.906428 156.1 20"'
assert item in m
for d in (-2, -1, -0.5, -0.2, -0.1, -0.05, 0.05, 0.1, 0.2, 0.5, 1, 2):
    out(f"bs-x{d:+g}", m.replace(item, f'<item objectid="3" transform="1 0 0 0 1 0 0 0 1 {181.906428 + d} 156.1 20"'))
    out(f"bs-y{d:+g}", m.replace(item, f'<item objectid="3" transform="1 0 0 0 1 0 0 0 1 181.906428 {156.1 + d} 20"'))
