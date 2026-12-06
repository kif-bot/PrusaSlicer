# Recording (#522-#525): drag and resize Preferences, Effective values and Layer range settings
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

def move_and_resize(label, name):
    w = popup(name)
    if not w:
        log(label, "not open"); return
    log(label, "open", R(w))
    hx, hy, _ = header_point(name)
    mouse("move", hx, hy, frames=3); time.sleep(0.6)
    drag(hx, hy, hx - 200, hy + 80, steps=20); time.sleep(0.4)
    x, y, ww, hh = popup(name)["rect"]
    mouse("move", x + ww - 4, y + hh - 4, frames=3); time.sleep(0.6)
    drag(x + ww - 4, y + hh - 4, x + ww + 80, y + hh + 40, steps=20); time.sleep(0.6)
    log(label, "after", R(popup(name)))
    close = header_parts(popup(name))["close"]
    click_node(close); time.sleep(0.5)

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
rec = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "x11grab", "-framerate", "10", "-video_size", "1600x1000",
                        "-i", ":99", "-map_metadata", "-1", "-c:v", "libx264", "-pix_fmt", "yuv420p", os.path.join(OUT, "drag.mp4")],
                       stdin=subprocess.PIPE)
key("Escape"); time.sleep(0.5)
try:
    key("P", ["ctrl"]); time.sleep(1); move_and_resize("preferences", "PreferencesPopup")
    key("Escape"); time.sleep(0.3)
    click_node(by_text("Perimeters")[0]); time.sleep(1); move_and_resize("effective-values", "EffectiveValuesPopup")
    select_cube(); key("W"); time.sleep(1.5)
    plus = [n for n in nodes() if "LayoutButton" in n["types"] and n.get("rect") and n["rect"][0] > 1400 and 85 <= n["rect"][1] <= 110]
    click_node(plus[0]); time.sleep(1.5)
    c = [n for n in nodes() if "AbstractButton" in n["types"] and n.get("rect") and n["rect"][0] >= 1224
         and (n.get("props") or {}).get("label") in ("Add modifier", "Infill", "Walls & perimeters", "Layers & surfaces", "Supports")]
    click_node(c[0]); time.sleep(1); move_and_resize("layer-range", "LayerRangeSettingsPopup")
except Exception as e:
    import traceback; traceback.print_exc(); log("DRAG ERR", repr(e)); shot("drag-error")
time.sleep(1)
rec.communicate(b"q", timeout=20)
a.stop()
