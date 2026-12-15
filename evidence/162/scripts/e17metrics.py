"""E17 G-code metrics: anchoring of extrusion starts, outer-before-inner perimeter order, travel per layer.

Usage: python3 -B e17metrics.py SCRIPTS_DIR GCODE[.gz] OUT_JSON [--layers z1,z2,...]

Per printed layer (after the first):
- every extrusion run (contiguous extruding moves, no travel in between) gets a start class:
  BELOW  the start point lies on an extrusion of the layer below (within half its width),
  LAYER  else it touches an extrusion already printed on this layer (within the half widths of both),
  AIR    otherwise.
  Reported for runs starting with an overhang/bridge role, and for all perimeter-type runs.
- outer-before-inner: points sampled every 0.5 mm along each external perimeter; a point counts when the nearest
  inner perimeter beside it (within 1.3 x the sum of the half widths) is printed later on the same layer.
- travel: length of the non-extruding XY moves per layer and of the move into the layer.
G2/G3 arcs are split into chords by gcodeparse.
"""
import sys, gzip, json, math, os, collections
sys.path.insert(0, sys.argv[1])
import gcodeparse as gp
import numpy as np
import shapely
import shapely.ops
from shapely import STRtree

BRIDGE_ROLES = ('Overhang perimeter', 'Bridge infill', 'Internal bridge infill')
PERIM_ROLES = ('External perimeter', 'Perimeter', 'Overhang perimeter', 'Gap fill')
SKIP_ROLES = ('Support material', 'Support material interface', 'Skirt/Brim', 'Skirt', 'Brim', 'Wipe tower', 'Custom', None)


def open_gcode(path):
    if path.endswith('.gz'):
        tmp = path[:-3]
        if not os.path.exists(tmp):
            with gzip.open(path, 'rb') as fi, open(tmp, 'wb') as fo:
                fo.write(fi.read())
        return tmp
    return path


# Held: within half the bead width + GAP mm of a line of the layer below (E17_GAP, default 0.01).
GAP = float(os.environ.get('E17_GAP', '0.01'))


def runs_of(segs):
    runs, cur = [], None
    for s in segs:
        r, t, w, x0, y0, x1, y1, e = s
        if e:
            if cur is None or cur['end'] != (x0, y0):
                cur = dict(start=(x0, y0), segs=[])
                runs.append(cur)
            cur['segs'].append(s)
            cur['end'] = (x1, y1)
        else:
            cur = None
    return runs


def main():
    path = open_gcode(sys.argv[2])
    out_json = sys.argv[3]
    detail_z = set()
    if '--layers' in sys.argv:
        detail_z = {round(float(z), 3) for z in sys.argv[sys.argv.index('--layers') + 1].split(',')}
    layers = [l for l in gp.parse(path) if any(s[7] for s in l['segs'])]
    res = dict(file=os.path.basename(sys.argv[2]), layers=len(layers), roles=collections.Counter(),
               bridge_rev=0, perim_rev=0, bridge_ends=0, bridge_ends_float=0, bridge_runs=0, bridge_air=0, bridge_sparse=0, bridge_layerfloat=0, bridge_air_first_mm=0.0, bridge_layer=0, bridge_below=0,
               perim_runs=0, perim_air=0, ext_before_inner_mm=0.0, ext_beside_inner_mm=0.0,
               ext_before_inner_layers=0, travel_mm=0.0, travel_into_layer_mm=0.0, travels_over_2mm=0,
               worst_layers=[], details={})
    prev_tree = prev_w = None
    hist = []  # (z, lines, widths) of the previous layers
    last_pos = None
    per_layer = []
    for li, layer in enumerate(layers):
        segs = layer['segs']
        ext = [s for s in segs if s[7] and s[0] not in ('Custom',)]
        # travel
        tr = 0.0; into = None; n2 = 0
        for s in segs:
            if not s[7]:
                d = math.hypot(s[5] - s[3], s[6] - s[4]); tr += d
                if d > 2: n2 += 1
        first_ext = next((s for s in segs if s[7]), None)
        if last_pos is not None and first_ext is not None:
            into = math.hypot(first_ext[3] - last_pos[0], first_ext[4] - last_pos[1])
        if ext:
            last_pos = (ext[-1][5], ext[-1][6])
        res['travel_mm'] += tr; res['travels_over_2mm'] += n2
        if into is not None: res['travel_into_layer_mm'] += into
        for s in ext: res['roles'][s[0]] += 1
        lines = shapely.linestrings([[(s[3], s[4]), (s[5], s[6])] for s in ext]) if ext else np.array([])
        widths = np.array([(s[2] or 0.45) for s in ext])
        tree = STRtree(lines) if len(lines) else None
        L = dict(z=layer['z'], travel=round(tr, 1), into=round(into, 1) if into is not None else None,
                 bridge_air=[], perim_air=0, ebi=0.0, bend_float=0)
        h = layer.get('h') or (layer['z'] - hist[-1][0] if hist else 0.2)
        blines, bw = [], []
        for (hz, hl, hw) in reversed(hist):
            if hz < layer['z'] - h - 0.011: break
            blines.append(hl); bw.append(hw)
        if blines:
            prev_lines = np.concatenate(blines); prev_w = np.concatenate(bw)
            prev_tree = STRtree(prev_lines) if len(prev_lines) else None
        else:
            prev_tree = None
        footprint = None
        if li > 0 and prev_tree is not None and ext:
            runs = runs_of(ext)
            seg_index = {}
            k = 0
            for ri, rn in enumerate(runs):
                for s in rn['segs']:
                    seg_index[k] = ri; k += 1
            run_first_seg = []
            k = 0
            for rn in runs:
                run_first_seg.append(k); k += len(rn['segs'])
            for ri, rn in enumerate(runs):
                r0 = rn['segs'][0][0]
                if r0 in SKIP_ROLES: continue
                w0 = rn['segs'][0][2] or 0.45
                p = shapely.Point(rn['start'])
                cls = 'AIR'; held = False
                cand = prev_tree.query(p, predicate='dwithin', distance=1.0)
                for c in cand:
                    if shapely.distance(p, prev_tree.geometries[c]) <= prev_w[c] / 2 + GAP:
                        cls = 'BELOW'; break
                if cls == 'AIR':
                    cand = tree.query(p, predicate='dwithin', distance=1.0)
                    for c in cand:
                        if c < run_first_seg[ri] and shapely.distance(p, lines[c]) <= (widths[c] + w0) / 2 + 0.01:
                            cls = 'LAYER'
                            # is the anchor itself held by the layer below where it is touched?
                            q = shapely.ops.nearest_points(lines[c], p)[0]
                            held = any(shapely.distance(q, prev_tree.geometries[k]) <= prev_w[k] / 2 + GAP
                                       for k in prev_tree.query(q, predicate='dwithin', distance=1.0))
                            if held: break
                    if cls == 'LAYER' and not held: cls = 'LAYERFLOAT'
                if cls == 'AIR':
                    if footprint is None:
                        footprint = shapely.buffer(shapely.union_all(shapely.buffer(prev_lines, 0.25)), 2.5).buffer(-2.5)
                        shapely.prepare(footprint)
                    if footprint.contains(p): cls = 'SPARSE'
                roles_in_run = [s[0] for s in rn['segs']]
                if cls in ('AIR', 'LAYERFLOAT', 'SPARSE') and rn['end'] != rn['start']:
                    pe = shapely.Point(rn['end'])
                    if any(shapely.distance(pe, prev_tree.geometries[k]) <= prev_w[k] / 2 + GAP
                           for k in prev_tree.query(pe, predicate='dwithin', distance=1.0)):
                        key = 'bridge_rev' if r0 in BRIDGE_ROLES else ('perim_rev' if r0 in PERIM_ROLES else None)
                        if key: res[key] += 1
                        if key == 'bridge_rev':
                            res.setdefault('bridge_rev_list', []).append(dict(
                                z=layer['z'], cls=cls, x=round(p.x, 2), y=round(p.y, 2), ex=round(pe.x, 2), ey=round(pe.y, 2),
                                roles=sorted(set(roles_in_run)), run_mm=round(sum(math.hypot(s[5]-s[3], s[6]-s[4]) for s in rn['segs']), 1),
                                start_gap=round(min([shapely.distance(p, prev_tree.geometries[k]) - prev_w[k] / 2
                                                     for k in prev_tree.query(p, predicate='dwithin', distance=5.0)] or [9.9]), 2)))
                if r0 in BRIDGE_ROLES:
                    res['bridge_runs'] += 1
                    res['bridge_' + {'AIR': 'air', 'LAYER': 'layer', 'BELOW': 'below', 'SPARSE': 'sparse', 'LAYERFLOAT': 'layerfloat'}[cls]] += 1
                    if cls in ('AIR', 'LAYERFLOAT'):
                        first = 0.0
                        for s in rn['segs']:
                            if s[0] != r0: break
                            first += math.hypot(s[5] - s[3], s[6] - s[4])
                        res['bridge_air_first_mm'] += first
                        L['bridge_air'].append(dict(cls=cls, role=r0, x=round(p.x, 2), y=round(p.y, 2), first_mm=round(first, 1), start_gap=round(min([shapely.distance(p, prev_tree.geometries[k]) - prev_w[k] / 2 for k in prev_tree.query(p, predicate='dwithin', distance=5.0)] or [9.9]), 2),
                                                    run_mm=round(sum(math.hypot(s[5]-s[3], s[6]-s[4]) for s in rn['segs']), 1)))
                if r0 in PERIM_ROLES or any(r in PERIM_ROLES for r in roles_in_run[:1]):
                    res['perim_runs'] += 1
                    if cls in ('AIR', 'LAYERFLOAT'):
                        res['perim_air'] += 1; L['perim_air'] += 1
            # bridge line ends: the ends of the straight lines of Bridge infill (longer than 2 widths) held by the layer
            # below (within half its width) or by an extrusion of this layer printed earlier that is itself held.
            def is_held(q):
                return any(shapely.distance(q, prev_tree.geometries[k]) <= prev_w[k] / 2 + GAP
                           for k in prev_tree.query(q, predicate='dwithin', distance=1.0))
            gi = 0
            for ri, rn in enumerate(runs):
                for s in rn['segs']:
                    if s[0] == 'Bridge infill':
                        wl = s[2] or 0.45
                        ln = math.hypot(s[5] - s[3], s[6] - s[4])
                        if ln > 2 * wl:
                            for (qx, qy) in ((s[3], s[4]), (s[5], s[6])):
                                q = shapely.Point(qx, qy)
                                ok = is_held(q)
                                if not ok:
                                    for c in tree.query(q, predicate='dwithin', distance=1.0):
                                        if c < gi and ext[c][0] != 'Bridge infill' and shapely.distance(q, lines[c]) <= (widths[c] + wl) / 2 + 0.01:
                                            if is_held(shapely.ops.nearest_points(lines[c], q)[0]):
                                                ok = True; break
                                res['bridge_ends'] += 1
                                if not ok:
                                    res['bridge_ends_float'] += 1; L['bend_float'] += 1
                    gi += 1
            # unsupported perimeter: length of perimeter (sampled every 0.5 mm, away from the segment ends) with neither the
            # layer below (is_held) nor an extrusion of this layer printed earlier within (w + w') / 2 beside it.
            # Extrusions of the same run count only from 2 mm of path back (a loop closing on its own start counts).
            cum = np.cumsum([math.hypot(e[5] - e[3], e[6] - e[4]) for e in ext])
            for i, s in enumerate(ext):
                if s[0] not in PERIM_ROLES:
                    continue
                wl = s[2] or 0.45
                ln = math.hypot(s[5] - s[3], s[6] - s[4])
                n = max(1, int(ln / 0.5))
                for j in range(n):
                    t = (j + 0.5) / n
                    q = shapely.Point(s[3] + t * (s[5] - s[3]), s[4] + t * (s[6] - s[4]))
                    if is_held(q):
                        continue
                    if any(c < i and (seg_index.get(c) != seg_index.get(i) or cum[i] - cum[c] > 2.0)
                           and shapely.distance(q, lines[c]) <= (widths[c] + wl) / 2 + 0.01
                           for c in tree.query(q, predicate='dwithin', distance=1.0)):
                        continue
                    res['perim_unsupported_mm'] = res.get('perim_unsupported_mm', 0.0) + ln / n
                    if s[0] == 'Overhang perimeter':
                        res['overhang_unsupported_mm'] = res.get('overhang_unsupported_mm', 0.0) + ln / n
            # outer before inner
            inner_idx = [i for i, s in enumerate(ext) if s[0] == 'Perimeter']
            if inner_idx:
                itree = STRtree(lines[inner_idx])
                for ri, rn in enumerate(runs):
                    if not any(s[0] == 'External perimeter' for s in rn['segs']): continue
                    for s in rn['segs']:
                        if s[0] != 'External perimeter': continue
                        seglen = math.hypot(s[5] - s[3], s[6] - s[4])
                        n = max(1, int(seglen / 0.5))
                        we = s[2] or 0.45
                        for j in range(n):
                            t = (j + 0.5) / n
                            q = shapely.Point(s[3] + (s[5] - s[3]) * t, s[4] + (s[6] - s[4]) * t)
                            cand = itree.query(q, predicate='dwithin', distance=1.5)
                            best = None
                            for c in cand:
                                gi = inner_idx[c]
                                d = shapely.distance(q, lines[gi])
                                if d <= 1.3 * (we + widths[gi]) / 2 and (best is None or d < best[0]):
                                    best = (d, gi)
                            if best is None: continue
                            res['ext_beside_inner_mm'] += seglen / n
                            if seg_index[best[1]] > ri:
                                res['ext_before_inner_mm'] += seglen / n; L['ebi'] += seglen / n
            if L['ebi'] > 1.0: res['ext_before_inner_layers'] += 1
        hist.append((layer['z'], lines if len(lines) else np.array([]), widths))
        L['ebi'] = round(L['ebi'], 1)
        per_layer.append(L)
        if round(layer['z'], 3) in detail_z:
            res['details'][str(layer['z'])] = L
    res['worst_bridge_layers'] = [dict(z=L['z'], n=len(L['bridge_air']), air=L['bridge_air'][:6])
                                  for L in sorted(per_layer, key=lambda L: -len(L['bridge_air']))[:8] if L['bridge_air']]
    res['worst_bend_layers'] = [dict(z=L['z'], n=L['bend_float']) for L in sorted(per_layer, key=lambda L: -L['bend_float'])[:8] if L['bend_float']]
    res['worst_ebi_layers'] = [dict(z=L['z'], mm=L['ebi']) for L in sorted(per_layer, key=lambda L: -L['ebi'])[:8] if L['ebi'] > 0]
    res['worst_perim_air_layers'] = [dict(z=L['z'], n=L['perim_air']) for L in sorted(per_layer, key=lambda L: -L['perim_air'])[:8] if L['perim_air']]
    res['travel_per_layer'] = [(L['z'], L['travel'], L['into']) for L in per_layer]
    del res['worst_layers']
    for k in ('bridge_air_first_mm', 'ext_before_inner_mm', 'ext_beside_inner_mm', 'travel_mm', 'travel_into_layer_mm'):
        res[k] = round(res[k], 1)
    res['roles'] = dict(res['roles'])
    json.dump(res, open(out_json, 'w'), indent=1)
    print(f"{res['file']}: layers {res['layers']} | bridge/overhang runs {res['bridge_runs']}: AIR {res['bridge_air']} "
          f"SPARSE {res['bridge_sparse']} LAYERFLOAT {res['bridge_layerfloat']} LAYER {res['bridge_layer']} BELOW {res['bridge_below']} (air first {res['bridge_air_first_mm']} mm) | perimeter runs "
          f"{res['perim_runs']} AIR {res['perim_air']} | ext before inner {res['ext_before_inner_mm']} / {res['ext_beside_inner_mm']} mm "
          f"({res['ext_before_inner_layers']} layers) | travel {res['travel_mm']} mm, into layers {res['travel_into_layer_mm']} mm")


if __name__ == '__main__':
    main()
