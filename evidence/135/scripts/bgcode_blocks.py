# bgcode_blocks.py A.bgcode B.bgcode: the blocks of two binary G-code files and the ones whose bytes differ.
import sys, struct
NAMES = {0: 'file metadata', 1: 'gcode', 2: 'slicer metadata', 3: 'printer metadata', 4: 'print metadata', 5: 'thumbnail'}
def blocks(d):
    out, p = [], 10  # file header: magic, version u32, checksum type u16
    while p < len(d):
        t, c, u = struct.unpack('<HHI', d[p:p + 8]); hs, cs = 8, u
        if c: cs, hs = struct.unpack('<I', d[p + 8:p + 12])[0], 12
        e = p + hs + (6 if t == 5 else 2) + cs + 4  # header, parameters, data, CRC32
        out.append((NAMES.get(t, t), d[p:e])); p = e
    return out
a, b = (blocks(open(f, 'rb').read()) for f in sys.argv[1:3])
print(f'{len(a)} and {len(b)} blocks')
for i, ((na, da), (nb, db)) in enumerate(zip(a, b)):
    if da != db: print(f'block {i} ({na}) differs')
