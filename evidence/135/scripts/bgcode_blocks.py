# bgcode_blocks.py A.bgcode B.bgcode: the blocks of two binary G-code files and the ones whose bytes differ. A differing
# uncompressed metadata block is also compared with its time and random ids (UUIDs) taken out.
import sys, struct, re
NAMES = {0: 'file metadata', 1: 'gcode', 2: 'slicer metadata', 3: 'printer metadata', 4: 'print metadata', 5: 'thumbnail'}
UUID = re.compile(r'[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}')
def blocks(d):
    out, p = [], 10  # file header: magic, version u32, checksum type u16
    while p < len(d):
        t, c, u = struct.unpack('<HHI', d[p:p + 8]); hs, cs = 8, u
        if c: cs, hs = struct.unpack('<I', d[p + 8:p + 12])[0], 12
        ps = 6 if t == 5 else 2  # parameters
        e = p + hs + ps + cs + 4  # header, parameters, data, CRC32
        out.append((NAMES.get(t, t), c, d[p:e], d[p + hs + ps:p + hs + ps + cs])); p = e
    return out
def normalized(data):
    text = data.decode('utf8', 'replace')
    text = re.sub(r'"time": "[^"]*"', '"time"', text)
    text = re.sub(r'(Produced on|date|time)=[^\n]*', r'\1=', text)
    return UUID.sub('UUID', text)
a, b = (blocks(open(f, 'rb').read()) for f in sys.argv[1:3])
print(f'{len(a)} and {len(b)} blocks')
for i, ((na, ca, ra, da), (nb, cb, rb, db)) in enumerate(zip(a, b)):
    if ra != rb:
        note = ''
        if na != 'gcode' and ca == 0 and cb == 0:
            note = ', the same without the time and ids' if normalized(da) == normalized(db) else ', differs also without the time and ids'
        print(f'block {i} ({na}) differs{note}')
