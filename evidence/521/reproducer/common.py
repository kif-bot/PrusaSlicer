import sys, os, json, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drv import *
os.makedirs(OUT, exist_ok=True)
HOME = os.path.abspath(os.environ.get("APPHOME", ".apphome"))
os.makedirs(HOME, exist_ok=True)
stl_cube(HOME + "/cube.stl")
RESULTS = {}
ONLY = os.environ.get("ONLY", "")

def R(n): return [round(x) for x in n["rect"]] if n and n.get("rect") else None

def win(name):
    return popup(name)

def canvas():
    r = by_id("RootItem")[0]["rect"]; return r

def info(name):
    w = win(name)
    if not w: return None
    hp = header_parts(w)
    return {"rect": R(w), "modal": (w.get("props") or {}).get("modal"),
            "handle": R(hp["handle"]), "pin": R(hp["pin"]), "max": R(hp["max"]), "close": R(hp["close"]),
            "tabs": R(hp["tabs"]), "buttons": R(hp["buttons"]), "header": R(hp["top"])}

def header_point(name):
    """A point in the empty part of the header: drag handle if any, else the buttons area left of the buttons."""
    w = win(name); hp = header_parts(w)
    if hp["handle"]:
        x, y, ww, hh = hp["handle"]["rect"]
        return x + min(ww / 2, 60), y + hh / 2, True
    if hp["buttons"]:
        x, y, ww, hh = hp["buttons"]["rect"]
        if ww > 60: return x + 20, y + hh / 2, False
    x, y, ww, hh = hp["top"]["rect"]
    return x + ww - 70, y + hh / 2, False

def test_dialog(label, name, opener, reopen=None, pin_test=True):
    if ONLY and label not in ONLY.split(","): return
    res = {}; RESULTS[label] = res
    try:
        opener(); time.sleep(1)
        i0 = info(name)
        if not i0:
            res["error"] = "did not open"; log(label, "did not open"); shot(label + "-not-open"); return
        res["open"] = i0; log(label, "open", json.dumps(i0))
        shot(label + "-1-open")
        # a) drag the header
        hx, hy, is_handle = header_point(name)
        res["drag_from_handle"] = is_handle
        drag(hx, hy, hx - 250, hy + 60)
        res["after_drag"] = R(win(name)); log(label, "after header drag", res["after_drag"])
        shot(label + "-2-dragged")
        # b) resize by bottom-right corner (shrink) and by the left edge (grow)
        x, y, w, h = win(name)["rect"]
        drag(x + w - 3, y + h - 3, x + w - 103, y + h - 83)
        res["after_corner_shrink"] = R(win(name))
        x, y, w, h = win(name)["rect"]
        drag(x + w - 3, y + h - 3, x + w + 117, y + h + 37)
        res["after_corner_grow"] = R(win(name))
        x, y, w, h = win(name)["rect"]
        drag(x + 1, y + h / 2, x - 79, y + h / 2)
        res["after_left_edge"] = R(win(name))
        log(label, "resize", res["after_corner_shrink"], res["after_corner_grow"], res["after_left_edge"])
        shot(label + "-3-resized")
        # c) try to throw it out of the canvas
        hx, hy, _ = header_point(name)
        drag(hx, hy, hx - 2500, hy - 2500, steps=8)
        res["after_drag_far_top_left"] = R(win(name))
        hx, hy, _ = header_point(name)
        drag(hx, hy, hx + 4000, hy + 4000, steps=8)
        res["after_drag_far_bottom_right"] = R(win(name))
        log(label, "off-canvas", res["after_drag_far_top_left"], res["after_drag_far_bottom_right"], "canvas", canvas())
        shot(label + "-4-offcanvas")
        # d) maximize / restore
        i = info(name)
        if i["max"]:
            click(i["max"][0] + 10, i["max"][1] + 10)
            res["after_maximize"] = R(win(name)); shot(label + "-5-maximized")
            hx, hy, _ = header_point(name)
            dclick(hx, hy)
            res["after_dclick_restore"] = R(win(name))
            hx, hy, _ = header_point(name)
            dclick(hx, hy)
            res["after_dclick_maximize"] = R(win(name))
            dclick(*header_point(name)[:2])
            res["after_dclick_restore2"] = R(win(name))
            log(label, "maximize", res["after_maximize"], res["after_dclick_restore"], res["after_dclick_maximize"], res["after_dclick_restore2"])
        # e) Escape
        key("Escape"); time.sleep(0.5)
        res["open_after_escape"] = bool(win(name)); log(label, "open after Esc", res["open_after_escape"])
        # f) close and reopen
        if win(name):
            click_node(header_parts(win(name))["close"]); time.sleep(0.5)
        res["open_after_close"] = bool(win(name))
        (reopen or opener)(); time.sleep(1)
        res["reopen_rect"] = R(win(name)); log(label, "reopen", res["reopen_rect"], "first open", i0["rect"])
        # g) pin
        i = info(name)
        if pin_test and i and i["pin"]:
            hx, hy, _ = header_point(name)
            drag(hx, hy, hx - 150, hy + 40)
            x, y, w, h = win(name)["rect"]
            drag(x + w - 3, y + h - 3, x + w + 37, y + h - 23)
            i = info(name)
            click(i["pin"][0] + 10, i["pin"][1] + 10); time.sleep(0.3)
            res["pinned_rect"] = R(win(name))
            shot(label + "-6-pinned")
            click_node(header_parts(win(name))["close"]); time.sleep(0.5)
            (reopen or opener)(); time.sleep(1)
            res["reopen_after_pin"] = R(win(name))
            log(label, "pinned", res["pinned_rect"], "reopened", res["reopen_after_pin"])
        if win(name):
            click_node(header_parts(win(name))["close"]); time.sleep(0.5)
    except Exception as e:
        import traceback; traceback.print_exc()
        res["error"] = repr(e); log(label, "ERR", repr(e)); shot(label + "-error")
        try:
            w = win(name)
            if w: click_node(header_parts(w)["close"])
        except Exception: pass

def click_id(prefix):
    def f():
        n = by_id(prefix)
        if not n: raise RuntimeError("no " + prefix)
        click_node(n[0])
    return f

def deselect():
    key("Escape"); time.sleep(0.5)

def select_cube():
    n = [n for n in nodes() if (n.get("props") or {}).get("text") == "cube.stl"]
    click_node(n[0]); time.sleep(1)

def open_material_settings():
    if not win("MaterialSelectionPopup"):
        click_id("MaterialSettingsButton_1")(); time.sleep(1)
    w = win("MaterialSelectionPopup")
    rows = [n for n in nodes() if n["id"].startswith("MaterialSelectionRow")] if w else []
    if not rows:
        rows = [n for n in by_text("Prusament PLA") if "LayoutButton" in n["types"]]
    row = rows[0]
    x, y, ww, hh = row["rect"]
    mouse("move", x + ww / 2, y + hh / 2, frames=3)
    cand = [n for n in nodes() if "LayoutButton" in n["types"] and n.get("rect")
            and y <= n["rect"][1] <= y + hh and n["rect"][2] <= 30 and n["rect"][0] > x]
    cand.sort(key=lambda n: n["rect"][0])
    log("material row", row["id"], R(row), "buttons", [(c["id"], R(c)) for c in cand])
    click_node(cand[0]); time.sleep(1)

def open_effective_values():
    deselect()
    click_node([n for n in by_text("Perimeters") if "StrikethroughText" in n["types"] or True][0])

