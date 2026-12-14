"""Writes ell.stl: an L profile extruded 20 mm along Y. A 6 mm wide column from the bed to 16 mm
carries an arm out to x = 30 mm between z = 8 and 16 mm, so the support under the arm starts on the bed.
usage: python3 gen_model.py <out.stl>"""
import sys

# The L profile in the XZ plane, counter-clockwise.
profile = [(0, 0), (6, 0), (6, 8), (30, 8), (30, 16), (0, 16)]
depth = 20.0


def facets():
    n = len(profile)
    # Caps: the L triangulated over its own corners, so no edge ends in the middle of another one.
    cap = [(0, 1, 2), (0, 2, 5), (2, 3, 4), (2, 4, 5)]
    for i, j, k in cap:
        a, b, c = profile[i], profile[j], profile[k]
        # The cap at y = 0 faces -y, the cap at y = depth faces +y.
        yield [(a[0], 0.0, a[1]), (b[0], 0.0, b[1]), (c[0], 0.0, c[1])]
        yield [(a[0], depth, a[1]), (c[0], depth, c[1]), (b[0], depth, b[1])]
    # Sides: one quad per edge of the profile, facing outwards.
    for i in range(n):
        (x0, z0), (x1, z1) = profile[i], profile[(i + 1) % n]
        p0, p1, p2, p3 = (x0, 0.0, z0), (x1, 0.0, z1), (x1, depth, z1), (x0, depth, z0)
        yield [p0, p2, p1]
        yield [p0, p3, p2]


def main(path):
    with open(path, 'w') as f:
        f.write('solid ell\n')
        for tri in facets():
            f.write(' facet normal 0 0 0\n  outer loop\n')
            for v in tri:
                f.write('   vertex %.4f %.4f %.4f\n' % v)
            f.write('  endloop\n endfacet\n')
        f.write('endsolid ell\n')


if __name__ == '__main__':
    main(sys.argv[1])
