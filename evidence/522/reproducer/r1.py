# Review round 1 checks (#524 #526 #530) and the follow-ups #541 (single-tab title) and #531 (pinned
# dialogs stay open)
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

PS = "PrintSettingsPopup"
MMU = os.path.abspath("src/slic3r-shared/test/data/wipe_tower.3mf")

def rect(name):
    w = popup(name); return R(w) if w else None

def open_ps():
    if not popup(PS):
        click_id("PrintSettingsButton_1")(); time.sleep(1)
    return rect(PS)

def close(name):
    w = popup(name)
    if w: click_node(header_parts(w)["close"]); time.sleep(0.5)

def crop(name, r, pad=10, scale=2):
    x, y, w, h = [int(v) for v in r]
    src = os.path.join(OUT, name + ".png")
    subprocess.run(["convert", src, "-crop", "%dx%d+%d+%d" % (w + 2 * pad, h + 2 * pad, max(0, x - pad), max(0, y - pad)),
                    "+repage", "-filter", "point", "-resize", "%d%%" % (scale * 100), os.path.join(OUT, name + "-zoom.png")])

def columns():
    out = {}
    for pre in ("ObjectListWindow", "LegendWindow", "SidebarStackLayout", "TopBar"):
        out[pre] = [R(n) for n in by_id(pre) if n.get("rect")][:2]
    return out

def section(name, fn):
    if ONLY and name not in ONLY.split(","): return
    try:
        fn()
    except Exception as e:
        import traceback; traceback.print_exc(); log(name, "ERR", repr(e)); shot(name + "-error")

a = App(HOME, files=[HOME + "/cube.stl"])

def s541():
    # Header of single-tab dialogs: Print settings and Effective values
    log("541 print settings", open_ps(), json.dumps(info(PS)))
    log("541 title", [(R(n), n.get("props")) for n in by_id("DialogTitle") if n.get("rect")])
    shot("541-print-settings"); crop("541-print-settings", info(PS)["header"])
    close(PS)
    key("Escape"); time.sleep(0.3)
    open_effective_values(); time.sleep(1)
    i = info("EffectiveValuesPopup"); log("541 effective values", json.dumps(i))
    if i:
        shot("541-effective-values"); crop("541-effective-values", i["header"])
        close("EffectiveValuesPopup")

def s531():
    # Pin Print settings away from the sidebar, then open Material settings and Printer settings
    open_ps()
    hx, hy, _ = header_point(PS)
    drag(hx, hy, hx - 520, hy + 60); time.sleep(0.3)
    i = info(PS); click(i["pin"][0] + 10, i["pin"][1] + 10); time.sleep(0.3)
    log("531 pinned print settings", rect(PS)); shot("531-1-print-settings-pinned")
    open_material_settings(); time.sleep(1)
    log("531 after opening material settings", [p for p, w in opened_popups()]); shot("531-2-material-settings-opened")
    key("Escape"); time.sleep(0.7)
    log("531 after Esc", [p for p, w in opened_popups()]); shot("531-3-after-esc")
    key("Escape"); time.sleep(0.7)
    log("531 after second Esc", [p for p, w in opened_popups()])
    key("Escape"); time.sleep(0.7)
    log("531 after third Esc", [p for p, w in opened_popups()]); shot("531-4-after-esc-esc-esc")
    # Unpinned: opening another dialog closes it again
    open_ps(); i = info(PS)
    if i and i["pin"]:
        click(i["pin"][0] + 10, i["pin"][1] + 10); time.sleep(0.3)
    open_material_settings(); time.sleep(1)
    log("531 unpinned, after opening material settings", [p for p, w in opened_popups()]); shot("531-5-unpinned")
    key("Escape"); key("Escape"); time.sleep(0.5)

def s530():
    # Header menu of a dialog moved to the right: opens at the pointer
    open_ps()
    hx, hy, _ = header_point(PS)
    drag(hx, hy, hx + 260, hy + 120); time.sleep(0.3)
    i = info(PS); log("530 moved", i["rect"], "handle", i["handle"])
    x, y, w, h = i["handle"]
    px, py = x + w - 15, y + h / 2
    mouse("move", px, py, frames=3); time.sleep(0.2)
    mouse("down", px, py, button="right", frames=2); mouse("up", px, py, button="right", frames=3); time.sleep(0.5)
    items = by_text("Reset size and position")
    log("530 pointer", [round(px), round(py)], "menu item", [R(n) for n in items], "canvas", canvas())
    shot("530-menu-at-pointer")
    key("Escape"); time.sleep(0.3)
    close(PS)

def s526():
    # Maximize in a small main window with both side panels, then Color mix in a narrow window
    a.resize_main(1280, 800); time.sleep(1)
    open_ps(); i = info(PS)
    click(i["max"][0] + 10, i["max"][1] + 10); time.sleep(1)
    log("526 maximized print settings", rect(PS), "panels", json.dumps(columns()), "canvas", canvas())
    shot("526-1-print-settings-small-window")
    close(PS)
    a.resize_main(1600, 960); time.sleep(1)

def s526mmu():
    a.resize_main(1280, 800); time.sleep(1)
    btn = by_id("ColorMixButton")
    if btn:
        click_node(btn[0]); time.sleep(1.5)
    i = info("ColorMixPopup")
    log("526 color mix", json.dumps(i))
    if i:
        click(i["max"][0] + 10, i["max"][1] + 10); time.sleep(1)
        rects = []
        for _ in range(6):
            rects.append(rect("ColorMixPopup")); time.sleep(0.4)
        st = get("/status")
        log("526 maximized color mix over 2 s", rects, "panels", json.dumps(columns()), "status", json.dumps(st))
        shot("526-2-color-mix-maximized")
        close("ColorMixPopup")

def s526preview():
    sl = [n for n in by_id("SliceButton") if n.get("rect")]
    log("526 slice button", [(R(n), n.get("props")) for n in sl])
    if sl: click_node(sl[0])
    time.sleep(3)
    key("Tab"); time.sleep(2)
    for _ in range(60):
        if [n for n in by_id("LegendWindow") if n.get("rect")]: break
        time.sleep(1)
    sl = [n for n in by_id("SliceButton") if n.get("rect")]
    if sl: click_node(sl[0]); time.sleep(5)
    for _ in range(60):
        if [n for n in by_id("LegendWindow") if n.get("rect")]: break
        time.sleep(1)
    log("526 preview legend", [R(n) for n in by_id("LegendWindow") if n.get("rect")]); shot("526-3-preview")
    col = sorted([n for n in by_id("CollapseButton") if n.get("rect")], key=lambda n: (n["rect"][0], n["rect"][1]))
    log("526 collapse buttons", [R(n) for n in col])
    if col:
        click_node(col[0]); time.sleep(1)
    key("P", ["ctrl"]); time.sleep(1)
    i = info("PreferencesPopup")
    if i:
        click(i["max"][0] + 10, i["max"][1] + 10); time.sleep(1)
        log("526 preview maximized preferences", rect("PreferencesPopup"), "panels", json.dumps(columns()))
        shot("526-3-preview-legend")
        close("PreferencesPopup")

def s524():
    open_effective_values(); time.sleep(1)
    w = popup("EffectiveValuesPopup")
    if w:
        x, y, ww, hh = w["rect"]
        log("524 effective values", R(w)); shot("524-1-effective-values")
        drag(x + ww - 3, y + hh - 3, x + 50, y + 50); time.sleep(0.5)
        log("524 shrunk to the minimum", rect("EffectiveValuesPopup")); shot("524-2-effective-values-narrowest")
        close("EffectiveValuesPopup")

start_initialized(a)
key("Escape"); time.sleep(0.5)
a.resize_main(1600, 960); time.sleep(1)
for name, fn in (("541", s541), ("531", s531), ("530", s530), ("526", s526), ("526preview", s526preview)):
    section(name, fn)
    key("Escape"); time.sleep(0.3)
a.stop()

# 5-slot project: Effective values with one column per tool, Color mix
if not ONLY or "mmu" in ONLY.split(","):
    a.files = [MMU]
    a.start(); time.sleep(2); key("Escape"); time.sleep(0.5)
    a.resize_main(1600, 960); time.sleep(1)
    section("mmu", s524)
    section("mmu", s526mmu)
    a.stop()
