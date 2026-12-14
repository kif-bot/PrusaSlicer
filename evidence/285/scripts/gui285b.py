#!/usr/bin/env python3
"""#285 GUI reproducer: rotate an object with the rotation gizmo so that it goes partly below the
bed, release, slice, and compare the sliced height with the object (standard library only).

Usage: gui285b.py <launcher> <scenario> <out dir> <models dir>
Scenarios (index.json of the models gives the expected heights):
  x45         box_flat.stl, rotate 45 degrees about X with the gizmo (right view), slice.
  y45         box_flat.stl, the same about Y (front view).
  layflat_x45 box_tilt30.stl, lay flat on the largest face first, then as x45.
  dialog_x45  box_flat.stl, rotate 45 degrees about X in the rotation panel of the gizmo.
  presliced_x45, presliced_y45
              box_flat.stl, slice first (Slice button, wait for SLICED), back to Prepare, rotate
              45 degrees with the gizmo, then back to Preview WITHOUT pressing Slice: auto-reslice
              (on by default) has to reslice the modified bed.
  midslice_x45
              box_flat.stl, find the gizmo handle first, then press Slice and go straight back to
              Prepare and drag while the bed is still slicing (the status badge of the bed is
              recorded before and after the drag to show whether the timing hit), then Preview
              without pressing Slice.

The app runs headless (Xvfb, openbox, software GL, a throwaway HOME) with the in-app test server.
A first start writes the app configuration; it is then marked initialized, so that the second
start shows no first-run wizard and uses the default printer.

Recorded (results.json), after the release of the gizmo:
  ui_size_z        the Z of the "Size" fields of the object panel (world bounding box height)
  place_on_bed     whether the "place on bed" button is shown: the app sees the selection off the
                   bed (|min z| > 0.01 mm)
and after slicing:
  gcode            first and last layer z of the exported G-code (";Z:" lines), layer count
  saved_3mf        the lowest and highest z of the object in the project saved right after the
                   slice (Save project as), computed from its mesh and transforms
A reproduction is a last layer z clearly below the expected height (the object cut at the bed),
or a saved project whose object is not on the bed.
"""
import base64, json, math, os, re, struct, subprocess, sys, time, urllib.request, zipfile, zlib
import xml.etree.ElementTree as ET

PORT = 18185
DISP = ":185"
AUTH = "Basic " + base64.b64encode(b"test:pw").decode()
LOG = None


def log(*a):
    s = " ".join(str(x) for x in a)
    print(s, flush=True)
    if LOG:
        LOG.write(s + "\n"); LOG.flush()


def call(method, path, body=None, raw=False, timeout=60):
    req = urllib.request.Request(f"http://127.0.0.1:{PORT}{path}", method=method, headers={"Authorization": AUTH})
    if body is not None:
        req.data = json.dumps(body).encode()
        req.add_header("Content-Type", "application/json")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        data = r.read()
    return data if raw else json.loads(data or b"null")


# ---------------------------------------------------------------- PNG (8-bit RGB/RGBA, no interlace)
def png_decode(data):
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        n, typ = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + n]
        pos += 12 + n
        if typ == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", chunk)
            assert depth == 8 and ctype in (2, 6) and inter == 0, (depth, ctype, inter)
            bpp = 3 if ctype == 2 else 4
        elif typ == b"IDAT":
            idat += chunk
    raw = zlib.decompress(idat)
    stride = w * bpp
    rows, prev, i = [], bytearray(stride), 0
    for _ in range(h):
        f = raw[i]; line = bytearray(raw[i + 1:i + 1 + stride]); i += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line)); prev = line
    return w, h, bpp, rows


def shot(out, name):
    data = call("GET", "/screenshot", raw=True)
    open(os.path.join(out, name + ".png"), "wb").write(data)
    return png_decode(data)


def changed_pixels(a, b, pred):
    """Pixels that differ between two screenshots and satisfy pred(r, g, b) in the second one."""
    w, h, bpp, ra = a
    _, _, _, rb = b
    pts = []
    for y in range(0, h, 2):
        la, lb = ra[y], rb[y]
        for x in range(0, w, 2):
            k = x * bpp
            if abs(la[k] - lb[k]) + abs(la[k + 1] - lb[k + 1]) + abs(la[k + 2] - lb[k + 2]) > 60 and pred(lb[k], lb[k + 1], lb[k + 2]):
                pts.append((x, y))
    return pts


def circle3(a, b, c):
    ax, ay = a; bx, by = b; cx, cy = c
    d = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by))
    if abs(d) < 1e-9:
        return None
    ux = ((ax * ax + ay * ay) * (by - cy) + (bx * bx + by * by) * (cy - ay) + (cx * cx + cy * cy) * (ay - by)) / d
    uy = ((ax * ax + ay * ay) * (cx - bx) + (bx * bx + by * by) * (ax - cx) + (cx * cx + cy * cy) * (bx - ax)) / d
    return ux, uy, math.hypot(ax - ux, ay - uy)


def fit_ring(pts, tol=2.5, iters=3000):
    """RANSAC circle: the thin ring wins over the solid handle and the axis lines."""
    import random
    rnd = random.Random(285)
    best, best_in = None, []
    for _ in range(iters):
        c = circle3(*rnd.sample(pts, 3))
        if not c or not (30 < c[2] < 600):
            continue
        inl = [p for p in pts if abs(math.hypot(p[0] - c[0], p[1] - c[1]) - c[2]) < tol]
        if len(inl) > len(best_in):
            best, best_in = c, inl
    cx, cy, r = best
    # Spread of the inlier angles: a real ring covers most of the circle.
    angles = sorted(math.degrees(math.atan2(y - cy, x - cx)) % 360 for x, y in best_in)
    gaps = [b - a for a, b in zip(angles, angles[1:])] + [angles[0] + 360 - angles[-1]]
    return cx, cy, r, {"inliers": len(best_in), "points": len(pts), "largest_gap_deg": round(max(gaps), 1)}


def largest_blob(pts):
    s = set(pts)
    best = []
    while s:
        start = s.pop(); comp = [start]; todo = [start]
        while todo:
            x, y = todo.pop()
            for q in ((x + 2, y), (x - 2, y), (x, y + 2), (x, y - 2)):
                if q in s:
                    s.remove(q); comp.append(q); todo.append(q)
        if len(comp) > len(best):
            best = comp
    return best


# ---------------------------------------------------------------- UI tree
def walk(t):
    stack = list(t.get("roots", []))
    while stack:
        n = stack.pop()
        yield n
        stack.extend(n.get("children", []))


def node_text(n):
    p = n.get("props") or {}
    for k in ("text", "label", "value"):
        if isinstance(p.get(k), str):
            return p[k]
    return None


def find_text(t, text):
    for n in walk(t):
        if node_text(n) is not None and node_text(n).strip() == text and n.get("visible", True) and n.get("rect"):
            return n
    return None


def subtree_texts(n):
    out = []
    stack = [n]
    while stack:
        m = stack.pop()
        if m.get("visible", True) and node_text(m):
            out.append(node_text(m))
        stack.extend(m.get("children", []))
    return out


def bed_status(t=None):
    """Text of the slicing status badge of the bed (SLICED, SLICING, UPDATING, SLICE, ...) and
    the label of the Slice button, with a time stamp."""
    t = t or call("GET", "/tree")
    marker = [" ".join(subtree_texts(n)) for n in walk(t) if n["id"].startswith("SlicingStateMarker") and n.get("visible", True)]
    button = [" ".join(subtree_texts(n)) for n in walk(t) if n["id"].startswith("SliceButton") and n.get("visible", True)]
    auto = [(m.get("props") or {}).get("checked") for n in walk(t) if n["id"].startswith("SidebarAutoReslice")
            for m in walk({"roots": [n]}) if m["id"].startswith("ToggleButton")]
    return {"t": round(time.time(), 2), "marker": marker, "slice_button": button, "auto_reslice_toggle": auto}


def switch_mode(name):
    """Prepare or Preview: the text button in Preview, the first or second mode switch in Prepare."""
    t = call("GET", "/tree")
    n = find_text(t, name)
    if n is None:
        sw = sorted((m for m in walk(t) if m["id"].startswith("ToolBarSwitchButton") and m.get("visible", True) and m.get("rect")),
                    key=lambda m: m["rect"][0])
        n = sw[0 if name == "Prepare" else 1] if len(sw) >= 2 else None
    if n is None:
        raise RuntimeError("mode switch not found: " + name)
    click(*centre(n))


def wait_status(want, timeout):
    """Poll the bed status until the badge reads want; returns the trace."""
    trace = []
    end = time.time() + timeout
    while time.time() < end:
        st = bed_status(); trace.append(st)
        if any(want == m for m in st["marker"]):
            break
        time.sleep(1)
    return trace


def find_handle(s0, s1, axis, res):
    pred = (lambda r, g, b: r > 120 and r > g + 60 and r > b + 60) if axis == "x" else (lambda r, g, b: g > 120 and g > r + 60 and g > b + 40)
    pts = changed_pixels(s0, s1, pred)
    log("ring pixels", len(pts))
    res["changed_pixels"] = {"ring": len(pts)}
    if len(pts) < 30:
        raise RuntimeError("rotation ring not found")
    cx, cy, r, quality = fit_ring(pts)
    res["ring"] = {"cx": cx, "cy": cy, "r": r, **quality}
    log("ring", res["ring"])
    # Only the handle (cube and cones) is pickable, not the ring line (RotationGizmo.cpp,
    # build_rotate_node: only the handle nodes have an AABB). Hover the handle so that the
    # gizmo sets its axis (on_transient_mouse), press on it and drag 45 degrees about the
    # ring centre; the angle is taken about the centre, so the radius does not matter.
    blob = largest_blob(pts)
    hx = sum(p[0] for p in blob) / len(blob); hy = sum(p[1] for p in blob) / len(blob)
    hr = math.hypot(hx - cx, hy - cy); ha = math.degrees(math.atan2(hy - cy, hx - cx))
    res["handle"] = {"x": hx, "y": hy, "pixels": len(blob), "radius": hr, "angle_deg": ha}
    log("handle", res["handle"])
    return cx, cy, hr, ha


def centre(n):
    x, y, w, h = n["rect"]
    return x + w / 2, y + h / 2


def ui_state(t):
    """Size fields of the object panel and the visibility of the place-on-bed button."""
    nodes = [n for n in walk(t) if n.get("visible", True) and n.get("rect")]
    size_label = next((n for n in nodes if node_text(n) == "Size"), None)
    size = None
    if size_label:
        y0 = size_label["rect"][1]
        fields = sorted((n for n in nodes if n["id"].startswith("InputText_") and 0 < n["rect"][1] - y0 < 50),
                        key=lambda n: n["rect"][0])
        try:
            size = [float(node_text(n)) for n in fields[:3]]
        except (TypeError, ValueError):
            size = [node_text(n) for n in fields[:3]]
    pob = [n for n in walk(t) if n["id"].startswith("PlaceOnBedButton")]
    return {"size": size, "place_on_bed_nodes": len(pob),
            "place_on_bed_visible": any(n.get("visible") and (n.get("props") or {}).get("enabled", True) for n in pob)}


# ---------------------------------------------------------------- input
def mouse(action, x, y, **kw):
    return call("POST", "/mouse", dict(action=action, x=x, y=y, **kw))


def click(x, y):
    mouse("move", x, y); mouse("down", x, y); mouse("up", x, y)


def key(k, mods=()):
    call("POST", "/key", {"action": "down", "key": k, "mods": list(mods)})
    call("POST", "/key", {"action": "up", "key": k, "mods": list(mods)})


def drag_arc(cx, cy, r, a0, a1, steps=30):
    """Left drag along a circle (angles in degrees, screen y down)."""
    pt = lambda a: (cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a)))
    x, y = pt(a0)
    mouse("move", x + 2, y); time.sleep(0.3); mouse("move", x, y); time.sleep(0.5); mouse("down", x, y)
    for k in range(1, steps + 1):
        x, y = pt(a0 + (a1 - a0) * k / steps)
        mouse("move", x, y); time.sleep(0.05)
    time.sleep(0.3)
    mouse("up", x, y)


# ---------------------------------------------------------------- app
class App:
    def __init__(self, launcher, home, out, name, args=()):
        self.launcher, self.home, self.out, self.name, self.args = launcher, home, out, name, list(args)

    def start(self):
        env = dict(os.environ, HOME=self.home, DISPLAY=DISP, LIBGL_ALWAYS_SOFTWARE="1")
        self.x = subprocess.Popen(["Xvfb", DISP, "-screen", "0", "1600x1000x24", "-nolisten", "tcp"])
        time.sleep(1.5)
        self.wm = subprocess.Popen(["openbox"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
        self.logf = open(os.path.join(self.out, f"app-{self.name}.log"), "w")
        self.app = subprocess.Popen(["dbus-run-session", "--", self.launcher, "--test", f"{PORT}:pw"] + self.args,
                                    env=env, stdout=self.logf, stderr=subprocess.STDOUT)
        for _ in range(240):
            try:
                if call("GET", "/status").get("ready"):
                    break
            except Exception:
                pass
            time.sleep(1)
        else:
            raise RuntimeError("app not ready")
        time.sleep(8)

    def stop(self):
        for p in (self.app, self.wm, self.x):
            p.terminate()
            try:
                p.wait(20)
            except subprocess.TimeoutExpired:
                p.kill(); p.wait()
        self.logf.close()


def mark_initialized(home):
    cfgs = [os.path.join(d, f) for d, _, fs in os.walk(home) for f in fs if f == "PrusaSlicer.json"]
    assert len(cfgs) == 1, cfgs
    d = json.load(open(cfgs[0]))
    d.setdefault("app_config_settings", {})["initialized"] = True
    json.dump(d, open(cfgs[0], "w"))
    return os.path.relpath(cfgs[0], home)


# ---------------------------------------------------------------- results
def gcode_layers(path):
    zs = []
    for line in open(path, errors="replace"):
        if line.startswith(";Z:"):
            zs.append(float(line[3:]))
    return {"layers": len(zs), "first_z": zs[0] if zs else None, "last_z": zs[-1] if zs else None}


def mat(s):
    v = [float(x) for x in s.split()]
    # 3MF: m00 m01 m02 m10 m11 m12 m20 m21 m22 m30 m31 m32 (row vectors)
    return [[v[0], v[3], v[6], v[9]], [v[1], v[4], v[7], v[10]], [v[2], v[5], v[8], v[11]]]


def apply(m, p):
    return tuple(m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + m[i][3] for i in range(3))


def mul(a, b):
    """Composition of two affine 3x4 matrices: a after b."""
    r = [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    for i in range(3):
        r[i].append(sum(a[i][k] * b[k][3] for k in range(3)) + a[i][3])
    return r


I4 = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0]]


def saved_extents(path):
    """Lowest and highest z of all build items of a 3MF, through components and transforms."""
    with zipfile.ZipFile(path) as z:
        name = next(n for n in z.namelist() if n.lower().endswith("3dmodel.model"))
        root = ET.fromstring(z.read(name))
    ns = root.tag.split("}")[0] + "}" if root.tag.startswith("{") else ""
    objs = {o.get("id"): o for o in root.iter(ns + "object")}

    def zs(oid, m):
        o = objs[oid]
        mesh = o.find(ns + "mesh")
        if mesh is not None:
            for v in mesh.iter(ns + "vertex"):
                yield apply(m, (float(v.get("x")), float(v.get("y")), float(v.get("z"))))[2]
        comps = o.find(ns + "components")
        if comps is not None:
            for c in comps.iter(ns + "component"):
                cm = mat(c.get("transform")) if c.get("transform") else I4
                yield from zs(c.get("objectid"), mul(m, cm))

    lo, hi = math.inf, -math.inf
    for it in root.iter(ns + "item"):
        m = mat(it.get("transform")) if it.get("transform") else I4
        for zv in zs(it.get("objectid"), m):
            lo, hi = min(lo, zv), max(hi, zv)
    return {"min_z": lo, "max_z": hi}


def wait_file(path, timeout):
    t0 = time.time(); last = -1
    while time.time() - t0 < timeout:
        if os.path.exists(path):
            s = os.path.getsize(path)
            if s > 0 and s == last:
                return True
            last = s
        time.sleep(2)
    return False


# ---------------------------------------------------------------- scenario
def main():
    global LOG
    launcher, scen, out, models = sys.argv[1:5]
    out = os.path.abspath(out); os.makedirs(out, exist_ok=True)
    LOG = open(os.path.join(out, "steps.log"), "w")
    index = json.load(open(os.path.join(models, "index.json")))
    model = "box_tilt30.stl" if scen.startswith("layflat") else "box_flat.stl"
    axis = "y" if scen.endswith("y45") else "x"
    expected = index[model]["after_lay_flat_then_x45"] if scen.startswith("layflat") else index[model][f"after_{axis}45"]
    res = {"scenario": scen, "model": model, "expected_height": expected}
    home = os.path.join(out, "home")
    os.makedirs(home, exist_ok=True)

    a = App(launcher, home, out, "first")
    a.start(); a.stop()
    res["config"] = mark_initialized(home)
    a = App(launcher, home, out, "run", [os.path.abspath(os.path.join(models, model))])
    a.start()
    try:
        t = call("GET", "/tree")
        res["welcome_popup_open"] = any(n["id"].startswith("WelcomePopup") and (n.get("props") or {}).get("opened") for n in walk(t))
        res["dialogs_at_start"] = call("GET", "/dialogs")
        item = find_text(t, model)
        log("object list item", item and item["rect"])
        if item:
            click(*centre(item)); time.sleep(1.5)
        res["before"] = ui_state(call("GET", "/tree"))
        log("before", res["before"])

        if scen.startswith("presliced"):
            sb = next((n for n in walk(call("GET", "/tree")) if n["id"].startswith("SliceButton") and n.get("visible", True)), None)
            res["preslice_button"] = sb is not None
            if sb:
                click(*centre(sb))
            res["preslice_trace"] = wait_status("SLICED", 120)
            log("preslice", res["preslice_trace"][-1])
            shot(out, "00_presliced")
            switch_mode("Prepare"); time.sleep(2)
            res["back_in_prepare"] = bed_status()
            log("back in prepare", res["back_in_prepare"])
            if item:
                click(*centre(item)); time.sleep(1.5)

        if scen.startswith("layflat"):
            key("0"); time.sleep(1.5)
            s0 = shot(out, "01_iso")
            key("f"); time.sleep(2)
            s1 = shot(out, "02_layflat_gizmo")
            blob = largest_blob(changed_pixels(s0, s1, lambda r, g, b: True))
            log("lay-flat blob", len(blob))
            if blob:
                bx = sum(p[0] for p in blob) / len(blob); by = sum(p[1] for p in blob) / len(blob)
                mouse("move", bx, by); time.sleep(1); click(bx, by); time.sleep(2)
            key("Escape"); time.sleep(1)
            res["after_layflat"] = ui_state(call("GET", "/tree"))
            shot(out, "03_after_layflat")
            log("after lay-flat", res["after_layflat"])

        key("6" if axis == "x" else "3"); time.sleep(1.5)
        s0 = shot(out, "04_view")
        key("r"); time.sleep(2)
        s1 = shot(out, "05_rotate_gizmo")
        if scen == "dialog_x45":
            t = call("GET", "/tree")
            fields = [n for n in walk(t) if n["id"].startswith("InputText_") and n.get("visible", True)
                      and any(m["id"].startswith("RotationDialog") for m in walk(t))]
            res["rotation_dialog_fields"] = [(n["id"], node_text(n), n["rect"]) for n in fields][:12]
            rot = [n for n in walk(t) if n["id"].startswith("RotationDialog")]
            res["rotation_dialog"] = bool(rot)
            # The relative rotation fields: the first three inputs inside the rotation dialog.
            inside = []
            if rot:
                rx, ry, rw, rh = rot[0]["rect"] or (0, 0, 0, 0)
                inside = sorted((n for n in fields if n["rect"] and rx <= n["rect"][0] <= rx + rw and ry <= n["rect"][1] <= ry + rh),
                                key=lambda n: (n["rect"][1], n["rect"][0]))
            if inside:
                x, y = centre(inside[0])
                click(x, y); time.sleep(0.5); key("a", ["ctrl"]); call("POST", "/text", {"text": "45"}); time.sleep(0.5)
                res["rotation_dialog_before_enter"] = [node_text(n) for n in walk(call("GET", "/tree")) if n["id"] == inside[0]["id"]]
                log("field before Enter", res["rotation_dialog_before_enter"])
                key("Enter")
                time.sleep(2)
                res["rotation_dialog_after_typing"] = [node_text(n) for n in walk(call("GET", "/tree")) if n["id"] == inside[0]["id"]]
            else:
                log("rotation dialog fields not found")
        elif scen.startswith("midslice"):
            cx, cy, hr, ha = find_handle(s0, s1, axis, res)
            key("Escape"); time.sleep(1.5)
            sb = next((n for n in walk(call("GET", "/tree")) if n["id"].startswith("SliceButton") and n.get("visible", True)), None)
            if sb is None:
                raise RuntimeError("Slice button not found")
            trace = [bed_status()]
            click(*centre(sb)); t_slice = time.time()
            switch_mode("Prepare")
            key("6" if axis == "x" else "3")
            t = call("GET", "/tree")
            if not any(n["id"].startswith("RotationDialog") and n.get("visible", True) for n in walk(t)):
                key("r")
            trace.append(bed_status())
            res["drag_start_after_slice_s"] = round(time.time() - t_slice, 2)
            drag_arc(cx, cy, hr, ha, ha + 45)
            trace.append(bed_status())
            res["midslice_trace"] = trace
            res["slicing_at_drag_start"] = any(m in ("SLICING", "UPDATING") for m in trace[1]["marker"]) or any("Cancel" in b for b in trace[1]["slice_button"])
            log("midslice", trace, "drag start", res["drag_start_after_slice_s"], "s after Slice")
            time.sleep(2)
        else:
            cx, cy, hr, ha = find_handle(s0, s1, axis, res)
            drag_arc(cx, cy, hr, ha, ha + 45)
            time.sleep(2)
        shot(out, "06_after_release")
        t = call("GET", "/tree")
        json.dump(t, open(os.path.join(out, "06_after_release_tree.json"), "w"))
        res["after_release"] = ui_state(t)
        log("after release", res["after_release"])
        key("Escape"); time.sleep(1.5)
        res["after_gizmo_closed"] = ui_state(call("GET", "/tree"))
        log("after gizmo closed", res["after_gizmo_closed"])

        # Slice and export.
        res["after_rotation_status"] = bed_status()
        log("after rotation", res["after_rotation_status"])
        t0 = time.time()
        if scen.startswith(("presliced", "midslice")):
            # Auto-reslice: go to Preview and do not press Slice.
            switch_mode("Preview")
            res["auto_reslice_trace"] = wait_status("SLICED", 120)
            res["auto_resliced"] = any(m == "SLICED" for m in res["auto_reslice_trace"][-1]["marker"])
            log("auto-reslice", res["auto_resliced"], res["auto_reslice_trace"][:3], res["auto_reslice_trace"][-1])
            time.sleep(3)
        else:
            t = call("GET", "/tree")
            sb = next((n for n in walk(t) if n["id"].startswith("SliceButton") and n.get("visible", True)), None)
            if sb:
                click(*centre(sb))
            time.sleep(20)
        shot(out, "07_sliced")
        gpath = os.path.join(out, "export.gcode")
        call("POST", "/dialogs/answers", {"answers": [{"kind": "file", "paths": [gpath]}]})
        key("g", ["ctrl"])
        res["gcode_written"] = wait_file(gpath, 240)
        res["slice_export_s"] = round(time.time() - t0, 1)
        if res["gcode_written"]:
            res["gcode"] = gcode_layers(gpath)
        log("gcode", res.get("gcode"))
        ppath = os.path.join(out, "saved.3mf")
        call("POST", "/dialogs/answers", {"answers": [{"kind": "file", "paths": [ppath]}]})
        key("s", ["ctrl", "shift"])
        if wait_file(ppath, 120):
            res["saved_3mf"] = saved_extents(ppath)
        log("saved", res.get("saved_3mf"))
        res["dialogs_at_end"] = call("GET", "/dialogs")
        shot(out, "08_end")
    except Exception as e:
        res["error"] = repr(e)
        log("ERROR", repr(e))
    finally:
        a.stop()

    g = res.get("gcode") or {}
    sv = res.get("saved_3mf") or {}
    height = None if sv.get("max_z") is None else sv["max_z"] - sv["min_z"]
    res["verdict"] = {
        "rotated": height is not None and abs(height - index[model]["height"]) > 0.5,
        "saved_min_z": sv.get("min_z"),
        "saved_height": height,
        "analytic_height": expected,
        "gcode_last_z": g.get("last_z"),
        # The slice ends clearly below the top of the object the app holds (and saved): cut at the bed.
        "reproduced_cut": height is not None and g.get("last_z") is not None and g["last_z"] < sv["max_z"] - 0.5,
        "saved_off_bed": sv.get("min_z") is not None and abs(sv["min_z"]) > 0.01,
    }
    json.dump(res, open(os.path.join(out, "results.json"), "w"), indent=1)
    log(json.dumps(res["verdict"]))


if __name__ == "__main__":
    main()
