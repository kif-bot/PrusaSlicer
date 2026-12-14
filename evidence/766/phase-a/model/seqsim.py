"""Python model of the libseqarrange check polygon (decimation + growth + envelope)."""
import math, random

G = 1.005
T = 650000.0
STEP = 100000
MAXG = 1000
MAXEXT = 100 * STEP
MAXREL = 0.1
MAXCOORD = (2**31 - 1) // 2 - 10 * STEP  # coord_t assumed int32? adjust below
MARGIN_K = 1 + 0.70710678118654752


def cross(o, a, b):
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])


def hull(points):
    pts = sorted(set(points))
    if len(pts) <= 2:
        return pts
    lo, up = [], []
    for p in pts:
        while len(lo) >= 2 and cross(lo[-2], lo[-1], p) <= 0:
            lo.pop()
        lo.append(p)
    for p in reversed(pts):
        while len(up) >= 2 and cross(up[-2], up[-1], p) <= 0:
            up.pop()
        up.append(p)
    return lo[:-1] + up[:-1]


def area2(poly):
    return sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1] for i in range(len(poly)))


def ccw(poly):
    return poly if area2(poly) >= 0 else poly[::-1]


def contains(poly, p):
    # convex ccw polygon, border counts as inside
    n = len(poly)
    if n < 3:
        return False
    for i in range(n):
        if cross(poly[i], poly[(i + 1) % n], p) < 0:
            return False
    return True


def box(points):
    xs = [p[0] for p in points]; ys = [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


def dp_open(pts, tol):
    tol2 = tol * tol
    out = [pts[0]]
    if len(pts) == 1:
        return out
    if len(pts) == 2:
        return out + [pts[1]]
    anchor, floater = 0, len(pts) - 1
    stack = [floater]
    while True:
        a, f = pts[anchor], pts[floater]
        if anchor + 1 == floater:
            take = True
        else:
            vx, vy = f[0] - a[0], f[1] - a[1]
            l2 = vx * vx + vy * vy
            best, furthest = None, anchor
            for i in range(anchor + 1, floater):
                p = pts[i]
                ax, ay = p[0] - a[0], p[1] - a[1]
                if l2 == 0:
                    d = ax * ax + ay * ay
                else:
                    t = ax * vx + ay * vy
                    if t <= 0:
                        d = ax * ax + ay * ay
                    elif t >= l2:
                        d = (p[0] - f[0]) ** 2 + (p[1] - f[1]) ** 2
                    else:
                        dt = t / l2
                        wx, wy = int(dt * vx), int(dt * vy)
                        d = (wx - ax) ** 2 + (wy - ay) ** 2
                if best is None or d > best:
                    best, furthest = d, i
            take = best <= tol2
        if take:
            out.append(pts[floater])
            anchor = floater
            stack.pop()
            if not stack:
                break
            floater = stack[-1]
        else:
            floater = furthest
            stack.append(floater)
    return out


def dp_closed(poly, tol):
    pts = list(poly) + [poly[0]]
    out = dp_open(pts, tol)
    return out[:-1]


def ext(obox):
    size = max(obox[2] - obox[0], obox[3] - obox[1])
    e = int(MAXREL * size)
    return min(max(e, MAXEXT), MAXCOORD)


def can_grow(cx, cy, obox, poly):
    e = ext(obox)
    lim = (max(obox[0] - e, -MAXCOORD), max(obox[1] - e, -MAXCOORD), min(obox[2] + e, MAXCOORD), min(obox[3] + e, MAXCOORD))
    xs = [int(p[0] * G) for p in poly]; ys = [int(p[1] * G) for p in poly]
    sx = (min(xs) + max(xs)) // 2 - cx if (min(xs) + max(xs)) >= 0 else -((-(min(xs) + max(xs))) // 2) - cx
    sy = (min(ys) + max(ys)) // 2 - cy if (min(ys) + max(ys)) >= 0 else -((-(min(ys) + max(ys))) // 2) - cy
    return min(xs) - sx >= lim[0] and max(xs) - sx <= lim[2] and min(ys) - sy >= lim[1] and max(ys) - sy <= lim[3]


def cdiv2(v):  # C++ integer division by 2 (toward zero)
    return int(v / 2) if abs(v) < 2**52 else (v // 2 if v >= 0 else -((-v) // 2))


def grow(cx, cy, poly):
    pts = [(int(p[0] * G), int(p[1] * G)) for p in poly]
    b = box(pts)
    sx = cdiv2(b[0] + b[2]) - cx
    sy = cdiv2(b[1] + b[3]) - cy
    return [(p[0] - sx, p[1] - sy) for p in pts]


def hull_or_box(points):
    h = hull(points)
    if len(h) < 3:
        b = box(points)
        h = [(b[0], b[1]), (b[2], b[1]), (b[2], b[3]), (b[0], b[3])]
    return ccw(h)


def decimate(poly, tol=T, with_info=False):
    """Non-extra-safety path. Returns (polygon, info)."""
    dec = dp_closed(ccw(list(poly)), tol)
    b = box(poly)
    cx, cy = cdiv2(b[0] + b[2]), cdiv2(b[1] + b[3])
    info = {'kept': len(dec), 'growths': 0, 'fallback': None}
    if len(dec) >= 4:
        ok = False
        g = 0
        while g < MAXG and not ok:
            if not can_grow(cx, cy, b, dec):
                break
            dec = grow(cx, cy, dec)
            g += 1
            ok = all(contains(dec, p) for p in poly)
        info['growths'] = g
        if not ok:
            dec = hull_or_box(poly)
            info['fallback'] = 'hull'
    else:
        dec = [(b[0], b[1]), (b[2], b[1]), (b[2], b[3]), (b[0], b[3])]
        info['fallback'] = 'box'
    return (dec, info) if with_info else dec


# --- cut depth / margin (port of calc_PolygonSequentialCutDepth) ---
HALF_SPANS = [0.02, 0.035, 0.06, 0.1, 0.17, 0.3, 0.52, 0.9]
BAND = 50000.0
DEPTH_NOISE = 10.0
CANDS = 8


def cut_depth(tol, poly):
    n = len(poly)
    if n < 3 or tol <= 0:
        return 0.0
    b = box(poly)
    cx, cy = 0.5 * (b[0] + b[2]), 0.5 * (b[1] + b[3])
    pts = [(p[0] - cx, p[1] - cy) for p in poly]
    h = [(p[0] - cx, p[1] - cy) for p in ccw(hull(poly))]
    na = []
    if len(h) >= 3:
        for k in range(len(h)):
            ex, ey = h[(k + 1) % len(h)][0] - h[k][0], h[(k + 1) % len(h)][1] - h[k][1]
            ang = math.atan2(-ex, ey)
            while na and ang < na[-1]:
                ang += 2 * math.pi
            na.append(ang)
    import bisect

    def unit(a):
        return math.cos(a), math.sin(a)

    def support(a):
        d = unit(a)
        if not na:
            return max(d[0] * p[0] + d[1] * p[1] for p in pts)
        first = na[0]
        unw = first + math.fmod(math.fmod(a - first, 2 * math.pi) + 2 * math.pi, 2 * math.pi)
        e = bisect.bisect_right(na, unw)
        v = e % len(h)
        return max(d[0] * h[(v + s) % len(h)][0] + d[1] * h[(v + s) % len(h)][1] for s in (len(h) - 1, 0, 1))

    def cands(a):
        d = unit(a)
        val = support(a)
        res = []
        for i, p in enumerate(pts):
            w = 1 - (val - (d[0] * p[0] + d[1] * p[1])) / BAND
            if w > 0:
                res.append((i, w))
        if len(res) > CANDS:
            res.sort(key=lambda c: (-c[1], c[0]))
            nw = res[CANDS][1]
            res = res[:CANDS]
            low = [(i, w - nw) for i, w in res if w > nw]
            if low:
                res = low
        s = sum(w for _, w in res)
        return [(i, w / s) for i, w in res]

    def counted(dep):
        if dep <= 0:
            return 0.0
        if dep <= tol:
            return dep
        return max(0.0, dep * (2 - dep / tol))

    cut = 0.0
    for k in range(64):
        ang = 2 * math.pi * (k + 0.5) / 64
        for hs in HALF_SPANS:
            st = cands(ang - hs); en = cands(ang + hs)
            dep = 0.0
            for si, sw in st:
                for ei, ew in en:
                    chx, chy = pts[ei][0] - pts[si][0], pts[ei][1] - pts[si][1]
                    nang = math.atan2(-chx, chy) if chx * chx + chy * chy > 0 else ang
                    off = math.remainder(nang - ang, 2 * math.pi)
                    off = min(max(off, -hs), hs)
                    nang = ang + off
                    nx, ny = unit(nang)
                    co = max(nx * pts[si][0] + ny * pts[si][1], nx * pts[ei][0] + ny * pts[ei][1])
                    dep += sw * ew * counted(support(nang) - co)
            cut = max(cut, dep)
    return cut


def margin(tol, poly):
    cd = cut_depth(tol, poly)
    w = min(max((cd - DEPTH_NOISE) / (0.5 * tol - DEPTH_NOISE), 0.0), 1.0)
    return w * tol * MARGIN_K


def envelope(tol, poly, m=None):
    b = box(poly)
    cx = math.floor((b[0] + b[2]) / 2); cy = math.floor((b[1] + b[3]) / 2)
    if m is None:
        m = margin(tol, poly)
    cs, sn, ds = [], [], []
    for k in range(64):
        a = 2 * math.pi * k / 64
        c, s = math.cos(a), math.sin(a)
        sup = max(c * (p[0] - cx) + s * (p[1] - cy) for p in poly)
        cs.append(c); sn.append(s); ds.append(max(0.0, sup) * G + m + 2)
    env = []
    for k in range(64):
        l = (k + 1) % 64
        det = cs[k] * sn[l] - cs[l] * sn[k]
        x = (ds[k] * sn[l] - ds[l] * sn[k]) / det
        y = (cs[k] * ds[l] - cs[l] * ds[k]) / det
        v = (round(cx + x), round(cy + y))
        if not env or env[-1] != v:
            env.append(v)
    while len(env) > 1 and env[0] == env[-1]:
        env.pop()
    return env


def check_polygon(poly, tol=T):
    env = envelope(tol, poly)
    dec = decimate(poly, tol)
    return hull_or_box(env + dec), env, dec


def support_fn(poly, ang):
    c, s = math.cos(ang), math.sin(ang)
    return max(c * p[0] + s * p[1] for p in poly)


def hausdorff_support(p1, p2, dirs=256):
    return max(abs(support_fn(p1, 2 * math.pi * k / dirs) - support_fn(p2, 2 * math.pi * k / dirs)) for k in range(dirs))


HEX = [(-3224558, 265986), (-2310559, -788222), (913999, -1054209), (3224558, -265986), (2310559, 788222), (-913999, 1054209)]


def noisy(poly, rng, amp=1):
    return [(x + rng.randint(-amp, amp), y + rng.randint(-amp, amp)) for x, y in poly]
