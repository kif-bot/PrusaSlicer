# Maximize scenario (#526): where does a maximized dialog go, and does it follow the panels?
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NAME = "PrintSettingsPopup"

def layout(t=None):
    t = t or tree()
    out = {"canvas": R(by_id("RootItem", t)[0])}
    for pre in ("HideSidebarsButton", "CollapseButton"):
        out[pre] = [R(n) for n in by_id(pre, t) if n.get("rect")]
    return out

def step(label):
    time.sleep(0.8)
    t = tree()
    w = popup(NAME, t)
    log("MAX", label, json.dumps({"dialog": R(w) if w else None, "layout": layout(t)}))
    shot("max-" + label)

def max_button():
    return info(NAME)["max"]

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
rec = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "x11grab", "-framerate", "10", "-video_size", "1600x1000",
                        "-i", ":99", "-map_metadata", "-1", "-c:v", "libx264", "-pix_fmt", "yuv420p", os.path.join(OUT, "max.mp4")],
                       stdin=subprocess.PIPE)
key("Escape"); time.sleep(0.5)
try:
    click_id("PrintSettingsButton_1")(); step("0-open")
    m = max_button(); click(m[0] + 10, m[1] + 10); step("1-maximized")
    # Collapse the object list (the collapse button left of the canvas centre)
    col = sorted([n for n in by_id("CollapseButton") if n.get("rect")], key=lambda n: n["rect"][0])
    if col:
        click_node(col[0]); step("2-object-list-collapsed")
        col = sorted([n for n in by_id("CollapseButton") if n.get("rect")], key=lambda n: n["rect"][0])
        click_node(col[0]); step("3-object-list-expanded")
    a.resize_main(1300, 800); step("4-smaller-window")
    a.resize_main(1600, 960); step("5-larger-window")
    m = max_button(); click(m[0] + 10, m[1] + 10); step("6-restored")
except Exception as e:
    import traceback; traceback.print_exc()
    log("MAX ERR", repr(e)); shot("max-error")
time.sleep(1)
rec.communicate(b"q", timeout=20)
a.stop()
