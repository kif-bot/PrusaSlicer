# Starts the desktop app headless with its test server and records what it shows at start.
# usage: gui.py clean|bad  (from the workdir root inside the build env)
import base64, json, os, shutil, subprocess, sys, time, urllib.request

MODE = sys.argv[1]
AUTH = "Basic " + base64.b64encode(b"test:pw").decode()
PORT = "18192" if MODE == "clean" else "18193"
DISP = ":192" if MODE == "clean" else ":193"
OUT = "evidence-920/out/ev/gui-" + MODE
HOME = os.path.abspath(".gui-" + MODE)
LAUNCHER = "build/src/slic3r-app-launcher/slic3r-app-launcher"
TEXT = "Some values of the presets cannot be used"

def req(method, path, timeout=60):
    r = urllib.request.Request("http://127.0.0.1:" + PORT + path, method=method,
                               headers={"Authorization": AUTH})
    with urllib.request.urlopen(r, timeout=timeout) as f:
        return f.read()

def tree():
    return json.loads(req("GET", "/tree"))

def texts(t):
    out = []
    def walk(n):
        p = n.get("props") or {}
        for k in ("text", "label"):
            if isinstance(p.get(k), str) and p[k]:
                out.append(p[k])
        for c in n.get("children", []):
            walk(c)
    for r in t["roots"]:
        walk(r)
    return out

def popup_open(t, name):
    found = []
    def walk(n):
        if n["id"].startswith(name) and (n.get("props") or {}).get("opened"):
            found.append(n)
        for c in n.get("children", []):
            walk(c)
    for r in t["roots"]:
        walk(r)
    return bool(found)

class App:
    def __init__(self, run):
        self.run = run
    def start(self):
        env = dict(os.environ, HOME=HOME, DISPLAY=DISP, LIBGL_ALWAYS_SOFTWARE="1")
        self.x = subprocess.Popen(["Xvfb", DISP, "-screen", "0", "1600x1000x24", "-nolisten", "tcp"])
        time.sleep(1.5)
        self.wm = subprocess.Popen(["openbox"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1)
        self.log = open(os.path.join(OUT, "app-%d.log" % self.run), "w")
        self.app = subprocess.Popen(["dbus-run-session", "--", LAUNCHER, "--test", PORT + ":pw"],
                                    env=env, stdout=self.log, stderr=subprocess.STDOUT)
        for _ in range(180):
            try:
                s = json.loads(req("GET", "/status"))
                if s.get("ready") or (s.get("main") or {}).get("ready"):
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
        self.log.close()

def shot(name):
    with open(os.path.join(OUT, name + "-canvas.png"), "wb") as f:
        f.write(req("GET", "/screenshot"))
    subprocess.run(["import", "-display", DISP, "-window", "root", os.path.join(OUT, name + "-screen.png")])

shutil.rmtree(HOME, ignore_errors=True)
os.makedirs(OUT, exist_ok=True); os.makedirs(HOME)

# First start: a new profile shows the welcome dialog; quit, mark the profile initialized.
a = App(1); a.start()
t = tree()
print("first start, welcome dialog:", popup_open(t, "WelcomePopup"))
a.stop()
cfgs = [os.path.join(d, f) for d, _, fs in os.walk(HOME) for f in fs if f == "PrusaSlicer.json"]
assert len(cfgs) == 1, cfgs
cfg = cfgs[0]
datadir = os.path.dirname(os.path.dirname(cfg))
d = json.load(open(cfg)); d.setdefault("app_config_settings", {})["initialized"] = True
json.dump(d, open(cfg, "w"))
if MODE == "bad":
    u = os.path.join(datadir, "presets/user/prusa-research-fff/PrusaResearch")
    os.makedirs(u, exist_ok=True)
    shutil.copy("evidence-920/preset-bad.yaml", os.path.join(u, "print-920 bad values.yaml"))
    print("user preset written")

# Second start: what the user sees.
a = App(2); a.start()
t = tree()
with open(os.path.join(OUT, "tree.json"), "w") as f:
    json.dump(t, f, indent=1)
print("welcome dialog:", popup_open(t, "WelcomePopup"))
hits = [s for s in texts(t) if TEXT in s or "920 bad values" in s or "solid_infill_every_layers" in s]
print("notification texts:", json.dumps(hits, indent=1))
shot("start")
a.stop()
