# Helper for driving the 3.0 desktop app through its in-app test server.
import base64, json, os, subprocess, sys, time, urllib.request

AUTH = "Basic " + base64.b64encode(b"test:pw").decode()
TPORT = os.environ.get("TPORT", "18137")
BASE = "http://127.0.0.1:" + TPORT
BUILD = os.environ.get("BUILD", "build")
XDISP = os.environ.get("XDISP", ":137")
OUT = os.environ.get("OUT", "out")
LOG = []

def req(method, path, body=None, timeout=60):
    data = json.dumps(body).encode() if body is not None else None
    r = urllib.request.Request(BASE + path, data=data, method=method,
                               headers={"Authorization": AUTH, "Content-Type": "application/json"})
    with urllib.request.urlopen(r, timeout=timeout) as f:
        return f.read()

def get(path): return json.loads(req("GET", path))
def post(path, body): return json.loads(req("POST", path, body) or b"{}")

def log(*a):
    s = " ".join(str(x) for x in a)
    print(s, flush=True); LOG.append(s)

def shot(name):
    png = req("GET", "/screenshot")
    with open(os.path.join(OUT, name + ".png"), "wb") as f:
        f.write(png)
    log("shot", name)

def xshot(name):
    subprocess.run(["import", "-window", "root", os.path.join(OUT, name + ".png")], check=False)
    log("xshot", name)

def tree(hidden=False):
    return get("/tree" + ("?include_hidden=1" if hidden else ""))

def walk(node, depth=0, parent=None):
    yield node, depth, parent
    for c in node.get("children", []):
        yield from walk(c, depth + 1, node)

def nodes(t=None):
    t = t or tree()
    for r in t["roots"]:
        for n, d, p in walk(r):
            yield n

def find(pred, t=None):
    return [n for n in nodes(t) if pred(n)]

def by_id(prefix, t=None):
    return [n for n in nodes(t) if n["id"].startswith(prefix)]

def by_text(s, t=None):
    out = []
    for n in nodes(t):
        p = n.get("props") or {}
        for k in ("text", "label"):
            if isinstance(p.get(k), str) and p[k] == s:
                out.append(n)
    return out

def center(n):
    x, y, w, h = n["rect"]
    return x + w / 2, y + h / 2

def mouse(action, x, y, **kw):
    b = {"action": action, "x": x, "y": y}; b.update(kw)
    return post("/mouse", b)

def click(x, y, frames=3):
    mouse("move", x, y, frames=1)
    mouse("down", x, y, frames=1)
    mouse("up", x, y, frames=frames)

def click_node(n, frames=3):
    x, y = center(n); click(x, y, frames)

def dclick(x, y):
    mouse("move", x, y, frames=1)
    mouse("down", x, y, frames=1)
    mouse("up", x, y, frames=1)
    mouse("double_click", x, y, frames=1)
    mouse("up", x, y, frames=3)

def drag(x0, y0, x1, y1, steps=12):
    mouse("move", x0, y0, frames=2)
    mouse("down", x0, y0, frames=2)
    for i in range(1, steps + 1):
        mouse("move", x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, frames=1)
    mouse("up", x1, y1, frames=4)

def key(k, mods=None, frames=3):
    b = {"action": "down", "key": k, "frames": 1}
    if mods: b["mods"] = mods
    post("/key", b); b["action"] = "up"; b["frames"] = frames; post("/key", b)

def opened_popups(t=None):
    out = []
    for n in nodes(t):
        if "Popup" in n["types"] and (n.get("props") or {}).get("opened"):
            win = next((c for c in n["children"] if "Window" in c["types"]), None)
            out.append((n["id"], win))
    return out

def popup(name, t=None):
    for pid, win in opened_popups(t):
        if pid.startswith(name):
            return win
    return None

def header_parts(win):
    """Returns dict with header row nodes of a Yoga::Dialog window."""
    top = next((c for c in win["children"] if any(g["class"] == "Rectangle" for g in c["children"])), win["children"][0])
    parts = {"top": top, "tabs": None, "buttons": None, "handle": None, "pin": None, "max": None, "close": None}
    for c in top["children"]:
        if c["class"] == "Rectangle":
            parts["buttons"] = c
            btns = c["children"]
            for b in btns:
                if b["id"].startswith("DialogCloseButton"):
                    parts["close"] = b
                elif "LayoutButton" in b["types"]:
                    tip = b
                    # pin is checkable and before maximize
                    if parts["pin"] is None and parts["max"] is None and len([x for x in btns if "LayoutButton" in x["types"] and not x["id"].startswith("DialogCloseButton")]) == 2:
                        parts["pin"] = b
                    elif parts["max"] is None:
                        parts["max"] = b
                elif "AbstractButton" in b["types"]:
                    parts["handle"] = b
        else:
            parts["tabs"] = c
    return parts

def stl_cube(path, s=20.0):
    v = [(x, y, z) for x in (0, s) for y in (0, s) for z in (0, s)]
    faces = [(0,2,3),(0,3,1),(4,5,7),(4,7,6),(0,1,5),(0,5,4),(2,6,7),(2,7,3),(0,4,6),(0,6,2),(1,3,7),(1,7,5)]
    with open(path, "w") as f:
        f.write("solid cube\n")
        for a, b, c in faces:
            f.write(" facet normal 0 0 0\n  outer loop\n")
            for i in (a, b, c):
                f.write("   vertex %g %g %g\n" % v[i])
            f.write("  endloop\n endfacet\n")
        f.write("endsolid cube\n")

def save_tree(name, hidden=False):
    with open(os.path.join(OUT, name + ".json"), "w") as f:
        json.dump(tree(hidden), f, indent=1)

def wait_ready(timeout=120):
    for _ in range(timeout):
        try:
            s = get("/status")
            if s.get("ready") or (s.get("main") or {}).get("ready"):
                return s
        except Exception:
            pass
        time.sleep(1)
    raise RuntimeError("app not ready")

class App:
    def __init__(self, home, screen="1600x1000", files=()):
        self.home = home; self.screen = screen; self.files = list(files)
    def start(self):
        os.makedirs(OUT, exist_ok=True); os.makedirs(self.home, exist_ok=True)
        import shutil
        shutil.rmtree(os.path.join(self.home, ".config/PrusaSlicer3-dev/backup_projects"), ignore_errors=True)
        cfg = os.path.join(self.home, ".config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json")
        if os.path.exists(cfg):
            d = json.load(open(cfg)); d.setdefault("app_config_settings", {})["initialized"] = True
            json.dump(d, open(cfg, "w"))
        env = dict(os.environ, HOME=self.home, DISPLAY=XDISP, LIBGL_ALWAYS_SOFTWARE="1")
        self.env = env
        self.x = subprocess.Popen(["Xvfb", XDISP, "-screen", "0", self.screen + "x24", "-nolisten", "tcp"])
        time.sleep(1.5)
        self.wm = subprocess.Popen(["openbox"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
        self.logf = open(os.path.join(OUT, "app-%d.log" % int(time.time())), "w")
        self.app = subprocess.Popen(["dbus-run-session", "--", BUILD + "/src/slic3r-app-launcher/slic3r-app-launcher",
                                     "--test", TPORT + ":pw", *self.files], env=env, stdout=self.logf, stderr=subprocess.STDOUT)
        s = wait_ready()
        time.sleep(3)
        for _ in range(3):
            w = popup("CrashedProjectsPopup")
            if not w: break
            b = [n for n in by_text("Discard all projects") if "AbstractButton" in n["types"]]
            log("crashed-projects dialog shown; discarding")
            if b: click_node(b[0]); time.sleep(1)
            for lab in ("Yes", "Discard", "OK"):
                c = [n for n in by_text(lab) if "AbstractButton" in n["types"]]
                if c: click_node(c[0]); time.sleep(1); break
        log("status", json.dumps(get("/status")))
        return s
    def xdo(self, *args):
        r = subprocess.run(["xdotool", *args], env=self.env, capture_output=True, text=True)
        return r.stdout.strip()
    def main_window(self):
        ids = self.xdo("search", "--onlyvisible", "--name", "PrusaSlicer").split()
        return ids[0] if ids else None
    def app_pid(self):
        r = subprocess.run(["pgrep", "-P", str(self.app.pid)], capture_output=True, text=True).stdout.split()
        # dbus-run-session -> children: dbus-daemon and the launcher
        for p in r:
            try:
                if "slic3r-app-launcher" in open("/proc/%s/cmdline" % p).read():
                    return int(p)
            except Exception:
                pass
        return self.app.pid
    def resize_main(self, w, h):
        win = self.main_window()
        subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "xwin.py"), str(win), str(w), str(h)], env=self.env)
        time.sleep(2.5)
        try: post("/mouse", {"action": "move", "x": 5, "y": 5, "frames": 3})
        except Exception: pass
        log("resize_main", w, h, "->", json.dumps(get("/status")), self.xdo("getwindowgeometry", win).replace("\n", " | "))
    def quit(self):
        try:
            key("Q", ["ctrl"], frames=1)
        except Exception as e:
            log("quit key err", repr(e))
        for i in range(60):
            if self.app.poll() is not None: break
            time.sleep(0.5)
        ok = self.app.poll() is not None
        log("ctrl+Q exited:", ok)
        if not ok:
            try: log("popups after ctrl+Q", [p for p, w in opened_popups()]); shot("quit-stuck")
            except Exception: pass
        return ok
    def config(self):
        try:
            return json.load(open(os.path.join(self.home, ".config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json")))
        except Exception as e:
            return {"error": repr(e)}
    def stop(self, graceful=True):
        if graceful and self.quit():
            graceful = False
        if graceful:
            win = self.main_window()
            if win:
                self.xdo("windowclose", win)
                for k in range(40):
                    if self.app.poll() is not None: break
                    time.sleep(0.5)
                    if k in (6, 16, 26):
                        try:
                            labs = []
                            for pid, w in opened_popups():
                                for n in walk(w) if w else []:
                                    pass
                            btns = [n for n in nodes() if "AbstractButton" in n["types"] and (n.get("props") or {}).get("label")]
                            labs = [n["props"]["label"] for n in btns]
                            log("exit: popups", [p for p, w in opened_popups()], "dialogs", json.dumps(get("/dialogs"))[:300])
                            for want in ("Don't save", "Do not save", "Discard", "Close without saving", "No", "Quit", "Exit"):
                                m = [n for n in btns if n["props"]["label"] == want]
                                if m:
                                    log("exit: clicking", want); click_node(m[0]); break
                        except Exception as e:
                            log("exit probe err", repr(e))
                log("exit: app exited gracefully" if self.app.poll() is not None else "exit: app still running, terminating")
        if self.app.poll() is None:
            self.app.terminate(); time.sleep(2)
        for p in (self.wm, self.x):
            p.terminate()
        time.sleep(1)
        with open(os.path.join(OUT, "steps.log"), "a") as f:
            f.write("\n".join(LOG) + "\n")

def start_initialized(app):
    """Start; if the welcome wizard shows, quit, mark the profile initialized and restart."""
    app.start()
    if popup("WelcomePopup"):
        app.stop()
        log("config before patch initialized=", app.config().get("app_config_settings", {}).get("initialized"))
        app.start()
    ok = not popup("WelcomePopup")
    log("welcome gone", ok)
    return ok

def dismiss_welcome():
    # Opening Preferences replaces the welcome modal (one modal dialog at a time); then close it.
    if not popup("WelcomePopup"):
        return True
    key("P", ["ctrl"]); time.sleep(1)
    w = popup("PreferencesPopup")
    if w:
        click_node(header_parts(w)["close"]); time.sleep(0.5)
    ok = not popup("WelcomePopup") and not popup("PreferencesPopup")
    log("welcome dismissed", ok)
    return ok

def walk_nodes(node):
    for n, d, p in walk(node):
        yield n
