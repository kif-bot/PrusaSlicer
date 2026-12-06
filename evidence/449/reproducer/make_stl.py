# Generates the reproducer STL files of fork issue #449.
import struct, sys, os
out = sys.argv[1]
bottom, top = (0.0, 0.0, 0.0), (0.0, 0.0, 10.0)
def tet(mirrored):
    x = -10.0 if mirrored else 10.0
    front, back = (x, -3.0, 5.0), (x, 3.0, 5.0)
    f = lambda a, b, c: (a, c, b) if mirrored else (a, b, c)
    return [f(bottom, top, back), f(top, bottom, front), f(bottom, back, front), f(top, front, back)]
first, second = tet(False), tet(True)
def write(name, tris):
    with open(os.path.join(out, name), 'wb') as fp:
        fp.write(b' ' * 80)
        fp.write(struct.pack('<I', len(tris)))
        for t in tris:
            fp.write(struct.pack('<3f', 0, 0, 0))
            for v in t:
                fp.write(struct.pack('<3f', *v))
            fp.write(b'\0\0')
write('tetrahedra-order-a.stl', first + second)
write('tetrahedra-order-b.stl', [first[0], second[1], first[1], second[0], second[3], first[2], first[3], second[2]])
write('tetrahedra-order-c.stl', [first[0], second[0], first[1], second[1], first[2], second[2], first[3], second[3]])
