# usage: python3 sphere.py N > sphere.stl: sphere of radius 20 mm standing on z = 0, N x N/2 segments
import math, sys
r, n = 20, int(sys.argv[1]); m = n // 2
def P(i, j):
    th, ph = math.pi * i / m, 2 * math.pi * j / n
    return (r * math.sin(th) * math.cos(ph), r * math.sin(th) * math.sin(ph), r * math.cos(th) + r)
print('solid s')
for i in range(m):
    for j in range(n):
        a, b, c, d = P(i, j), P(i + 1, j), P(i + 1, j + 1), P(i, j + 1)
        for t in ((a, b, c), (a, c, d)):
            if len(set(t)) < 3:
                continue
            print('facet normal 0 0 0\nouter loop\n' + ''.join('vertex %.6f %.6f %.6f\n' % v for v in t) + 'endloop\nendfacet')
print('endsolid s')
