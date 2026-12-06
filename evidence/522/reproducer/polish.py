# Scenarios #527-#530: font-scaled sizes, pinned position after a temporary shrink, ColorMix minimum,
# reset action and pin tooltip
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

PS = "PrintSettingsPopup"

def rect(name):
    w = popup(name); return R(w) if w else None

def open_ps():
    if not popup(PS):
        click_id("PrintSettingsButton_1")(); time.sleep(1)
    return rect(PS)

def close(name):
    w = popup(name)
    if w: click_node(header_parts(w)["close"]); time.sleep(0.5)

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
key("Escape"); time.sleep(0.5)

# 528: pinned Print settings low in the window, shrink the main window, grow it again
try:
    a.resize_main(1600, 960)
    log("528 open", open_ps())
    hx, hy, _ = header_point(PS)
    drag(hx, hy, hx - 200, hy + 180); time.sleep(0.3)
    i = info(PS); click(i["pin"][0] + 10, i["pin"][1] + 10); time.sleep(0.3)
    placed = rect(PS); log("528 placed+pinned", placed); shot("528-1-placed")
    a.resize_main(1100, 640); log("528 small window", rect(PS)); shot("528-2-small")
    a.resize_main(1600, 960); log("528 large again", rect(PS), "placed", placed); shot("528-3-large-again")
except Exception as e:
    import traceback; traceback.print_exc(); log("528 ERR", repr(e)); shot("528-error")

# 530: pin tooltip, header menu, reset
try:
    i = info(PS)
    mouse("move", i["pin"][0] + 10, i["pin"][1] + 10, frames=3); time.sleep(1.5)
    shot("530-1-pin-tooltip-pinned")
    log("530 pin tooltip", [n["props"].get("text") for n in nodes() if "Tooltip" in n["types"] and (n.get("props") or {}).get("text")][:5])
    hx, hy, _ = header_point(PS)
    mouse("move", hx, hy, frames=3); time.sleep(0.2)
    mouse("down", hx, hy, button="right", frames=2); mouse("up", hx, hy, button="right", frames=3); time.sleep(0.5)
    items = by_text("Reset size and position")
    log("530 menu items", [R(n) for n in items]); shot("530-2-header-menu")
    if items:
        click_node(items[0]); time.sleep(0.7)
    log("530 after reset", rect(PS), "pinned", info(PS)["pin"]); shot("530-3-reset")
    i = info(PS)
    mouse("move", i["pin"][0] + 10, i["pin"][1] + 10, frames=3); time.sleep(1.5)
    shot("530-4-pin-tooltip-unpinned")
    close(PS)
    log("530 reopen", open_ps()); close(PS)
except Exception as e:
    import traceback; traceback.print_exc(); log("530 ERR", repr(e)); shot("530-error")

a.stop()

# 527: maximum font size (18 pt)
try:
    cfg = os.path.join(HOME, ".config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json")
    d = json.load(open(cfg)); s = d.setdefault("app_config_settings", {})
    log("527 font_size before", s.get("font_size")); s["font_size"] = 18
    json.dump(d, open(cfg, "w"))
    a.start(); key("Escape"); time.sleep(0.5)
    log("527 print settings at 18 pt", open_ps()); shot("527-print-settings-18pt")
    close(PS)
    a.stop()
except Exception as e:
    import traceback; traceback.print_exc(); log("527 ERR", repr(e))

# 529: Color mix in the smallest main window (a 5-slot MMU3 project enables Color mix)
try:
    cfg = os.path.join(HOME, ".config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json")
    d = json.load(open(cfg)); d.setdefault("app_config_settings", {})["font_size"] = 11
    json.dump(d, open(cfg, "w"))
    a.files = [os.path.abspath("src/slic3r-shared/test/data/wipe_tower.3mf")]
    a.start(); time.sleep(2)
    log("529 popups at start", [p for p, w in opened_popups()])
    key("Escape"); time.sleep(0.5)
    a.resize_main(1100, 640)
    btn = by_id("ColorMixButton")
    log("529 button", [R(n) for n in btn])
    if btn:
        click_node(btn[0]); time.sleep(1.5)
    pops = [p for p, w in opened_popups()]
    log("529 popups", pops)
    if popup("ColorMixPopup"):
        log("529 color mix rect", rect("ColorMixPopup"), "canvas", canvas()); shot("529-color-mix-small-window")
        x, y, w, h = popup("ColorMixPopup")["rect"]
        drag(x + w - 3, y + h - 3, x + w - 303, y + h - 303)
        log("529 after shrinking with the grip", rect("ColorMixPopup")); shot("529-color-mix-shrunk")
    else:
        shot("529-not-opened")
    a.stop()
except Exception as e:
    import traceback; traceback.print_exc(); log("529 ERR", repr(e))
