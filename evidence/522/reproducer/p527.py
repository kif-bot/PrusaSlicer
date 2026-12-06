# #527 at 200 %: application font size 22 pt (2x the 11 pt default), Print settings opened fresh (not pinned)
# in a 1600x960 main window, and the same at the default 11 pt
import sys, os, json, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

PS = "PrintSettingsPopup"

def rect(name):
    w = popup(name); return R(w) if w else None

def set_font(size):
    cfg = os.path.join(HOME, ".config/PrusaSlicer3-dev/shared_runtime/PrusaSlicer.json")
    d = json.load(open(cfg)); s = d.setdefault("app_config_settings", {})
    log("527 font_size was", s.get("font_size"), "set", size); s["font_size"] = size
    json.dump(d, open(cfg, "w"))

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
key("Escape"); time.sleep(0.5)
a.resize_main(1600, 960); time.sleep(1)
click_id("PrintSettingsButton_1")(); time.sleep(1)
log("527 print settings at 11 pt", rect(PS), "canvas", canvas()); shot("527-print-settings-11pt")
key("Escape"); time.sleep(0.5)
a.stop()

for size in (22,):
    set_font(size)
    a.start(); time.sleep(2); key("Escape"); time.sleep(0.5)
    a.resize_main(1600, 960); time.sleep(1)
    click_id("PrintSettingsButton_1")(); time.sleep(1)
    w = popup(PS)
    log("527 print settings at %d pt" % size, rect(PS), "canvas", canvas(),
        "pin checked", (header_parts(w)["pin"] or {}).get("props") if w else None)
    shot("527-print-settings-%dpt" % size)
    key("Escape"); time.sleep(0.5)
    a.stop()
