# Esc hierarchy scenario (#521): which layer does each Esc press act on?
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

def selected():
    return bool(by_text("More settings"))

def tool():
    return bool(by_id("HeightRangeDialog"))

def state(*names):
    t = tree()
    s = {n: bool(popup(n, t)) for n in names}
    s["object_selected"] = bool(by_text("More settings", t))
    s["height_range_tool"] = bool(by_id("HeightRangeDialog", t))
    s["imgui_popup_open"] = bool([n for n in nodes(t) if "ComboBox" in n["types"] and (n.get("props") or {}).get("popup_open")])
    return s

def esc(step, *names):
    key("Escape"); time.sleep(0.7)
    s = state(*names); log("ESC", step, json.dumps(s)); shot("esc-" + step)
    return s

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
rec = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "x11grab", "-framerate", "10", "-video_size", "1600x1000",
                        "-i", ":99", "-map_metadata", "-1", "-c:v", "libx264", "-pix_fmt", "yuv420p", os.path.join(OUT, "esc.mp4")],
                       stdin=subprocess.PIPE)
key("Escape"); time.sleep(0.5)

# A) Object "More settings": Esc must close the dialog, not deselect the object
select_cube(); click_node(by_text("More settings")[0]); time.sleep(1)
log("A open", json.dumps(state("OverrideSettingsPopup"))); shot("esc-A0-override-open")
esc("A1-override", "OverrideSettingsPopup")
esc("A2-override", "OverrideSettingsPopup")

# B) Height range tool + Layer range settings: dialog, then tool, then selection
try:
    select_cube(); key("W"); time.sleep(1.5)
    plus = [n for n in nodes() if "LayoutButton" in n["types"] and n.get("rect") and n["rect"][0] > 1400 and 85 <= n["rect"][1] <= 110]
    click_node(plus[0]); time.sleep(1.5)
    c = [n for n in nodes() if "AbstractButton" in n["types"] and n.get("rect") and n["rect"][0] >= 1224
         and (n.get("props") or {}).get("label") in ("Add modifier", "Infill", "Walls & perimeters", "Layers & surfaces", "Supports")]
    click_node(c[0]); time.sleep(1)
    log("B open", json.dumps(state("LayerRangeSettingsPopup"))); shot("esc-B0-layer-range-open")
    esc("B1-layer-range", "LayerRangeSettingsPopup")
    esc("B2-layer-range", "LayerRangeSettingsPopup")
    esc("B3-layer-range", "LayerRangeSettingsPopup")
except Exception as e:
    log("B ERR", repr(e)); shot("esc-B-error")

# C) Material selection + its child Material settings, parent focused: child closes first
try:
    key("Escape"); time.sleep(0.5)
    open_material_settings()
    hx, hy, _ = header_point("MaterialSelectionPopup")
    click(hx, hy); time.sleep(0.5)
    log("C open", json.dumps(state("MaterialSelectionPopup", "MaterialSettingsPopup"))); shot("esc-C0-material-open")
    esc("C1-material", "MaterialSelectionPopup", "MaterialSettingsPopup")
    esc("C2-material", "MaterialSelectionPopup", "MaterialSettingsPopup")
except Exception as e:
    log("C ERR", repr(e)); shot("esc-C-error")

# D) Text edit in Print settings: Esc cancels the edit, the next Esc closes the dialog
try:
    click_id("PrintSettingsButton_1")(); time.sleep(1)
    w = popup("PrintSettingsPopup")
    fields = [n for n in walk_nodes(w) if "InputText" in "".join(n["types"]) and n.get("rect")]
    log("D fields", [(n["id"], n["rect"]) for n in fields[:3]])
    click_node(fields[0]); time.sleep(0.5)
    post("/text", {"text": "7"}); time.sleep(0.5)
    shot("esc-D0-editing")
    esc("D1-text-edit", "PrintSettingsPopup")
    esc("D2-text-edit", "PrintSettingsPopup")
except Exception as e:
    log("D ERR", repr(e)); shot("esc-D-error")

# E) Preferences (modal) with an open combo list: combo first, then the dialog
try:
    key("P", ["ctrl"]); time.sleep(1)
    w = popup("PreferencesPopup")
    combos = [n for n in walk_nodes(w) if "ComboBox" in n["types"] and n.get("rect")]
    log("E combos", [(n["id"], n["rect"]) for n in combos[:3]])
    click_node(combos[0]); time.sleep(0.7)
    shot("esc-E0-prefs-combo-open")
    esc("E1-prefs", "PreferencesPopup")
    esc("E2-prefs", "PreferencesPopup")
except Exception as e:
    log("E ERR", repr(e)); shot("esc-E-error")

time.sleep(1)
rec.communicate(b"q", timeout=20)
a.stop()
