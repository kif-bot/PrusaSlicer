# Geometry scenario (#522-#525): drag cue, Preferences, Effective values, Layer range settings
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *
import common

def crop(name, rect, pad=40, scale=3):
    x, y, w, h = [int(v) for v in rect]
    src = os.path.join(OUT, name + ".png")
    subprocess.run(["convert", src, "-crop", "%dx%d+%d+%d" % (w + 2 * pad, h + 2 * pad, max(0, x - pad), max(0, y - pad)),
                    "+repage", "-filter", "point", "-resize", "%d%%" % (scale * 100), os.path.join(OUT, name + "-zoom.png")])

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
key("Escape"); time.sleep(0.5)

# 522: header of Print settings, mouse over the empty header part, and the resize grip
click_id("PrintSettingsButton_1")(); time.sleep(1)
i = info("PrintSettingsPopup"); log("522 print settings", json.dumps(i))
hx, hy, is_handle = header_point("PrintSettingsPopup")
mouse("move", hx, hy, frames=3); time.sleep(0.3)
shot("522-header-hover"); crop("522-header-hover", i["header"], pad=10, scale=2)
mouse("move", 5, 500, frames=3); time.sleep(0.3)
x, y, w, h = win("PrintSettingsPopup")["rect"]
shot("522-grip"); crop("522-grip", [x + w - 30, y + h - 30, 30, 30], pad=10, scale=4)
click_node(header_parts(win("PrintSettingsPopup"))["close"]); time.sleep(0.5)

def open_ev():
    key("Escape"); time.sleep(0.3)
    click_node(by_text("Perimeters")[0])

def open_lrs():
    if not by_id("HeightRangeDialog"):
        select_cube(); key("W"); time.sleep(1.5)
        plus = [n for n in nodes() if "LayoutButton" in n["types"] and n.get("rect") and n["rect"][0] > 1400 and 85 <= n["rect"][1] <= 110]
        click_node(plus[0]); time.sleep(1.5)
    c = [n for n in nodes() if "AbstractButton" in n["types"] and n.get("rect") and n["rect"][0] >= 1224
         and (n.get("props") or {}).get("label") in ("Add modifier", "Infill", "Walls & perimeters", "Layers & surfaces", "Supports")]
    click_node(c[0])

test_dialog("preferences", "PreferencesPopup", lambda: key("P", ["ctrl"]))
test_dialog("effective-values", "EffectiveValuesPopup", open_ev, pin_test=False)
test_dialog("layer-range", "LayerRangeSettingsPopup", open_lrs)

json.dump(common.RESULTS, open(os.path.join(OUT, "results.json"), "w"), indent=1)
a.stop()
