# Review round 1 of the #541/#531 PR: header crops (#522 #541) and a pinned Material settings (#531)
# Crops are recorded in crops.json and cut from the full screenshots afterwards (zoom.py).
import sys, os, json, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

PS = "PrintSettingsPopup"
MS = "MaterialSettingsPopup"
MSEL = "MaterialSelectionPopup"
CROPS = []

def crop(name, r, pad=10, scale=2):
    CROPS.append({"name": name, "rect": [int(v) for v in r], "pad": pad, "scale": scale})
    with open(os.path.join(OUT, "crops.json"), "w") as f:
        json.dump(CROPS, f, indent=1)

def rect(name):
    w = popup(name); return R(w) if w else None

def opened():
    return [p.rsplit("_", 1)[0] for p, w in opened_popups() if not p.startswith("Popup_")]

def open_ps():
    if not popup(PS):
        click_id("PrintSettingsButton_1")(); time.sleep(1)
    return rect(PS)

def close(name):
    w = popup(name)
    if w: click_node(header_parts(w)["close"]); time.sleep(0.7)

def section(name, fn):
    if ONLY and name not in ONLY.split(","): return
    try:
        fn()
    except Exception as e:
        import traceback; traceback.print_exc(); log(name, "ERR", repr(e)); shot(name + "-error")

def s522():
    open_ps(); i = info(PS); log("522 print settings", json.dumps(i))
    hx, hy, _ = header_point(PS)
    mouse("move", hx, hy, frames=3); time.sleep(0.3)
    shot("522-header-hover"); crop("522-header-hover", i["header"], pad=10, scale=2)
    mouse("move", 5, 500, frames=3); time.sleep(0.3)
    x, y, w, h = i["rect"]
    shot("522-grip"); crop("522-grip", [x + w - 30, y + h - 30, 30, 30], pad=10, scale=4)
    close(PS)

def s541():
    log("541 print settings", open_ps(), json.dumps(info(PS)))
    log("541 title", [(R(n), n.get("props")) for n in by_id("DialogTitle") if n.get("rect")])
    shot("541-print-settings"); crop("541-print-settings", info(PS)["header"])
    close(PS)
    key("Escape"); time.sleep(0.3)
    open_effective_values(); time.sleep(1)
    i = info("EffectiveValuesPopup"); log("541 effective values", json.dumps(i))
    log("541 title", [(R(n), n.get("props")) for n in by_id("DialogTitle") if n.get("rect")])
    if i:
        shot("541-effective-values"); crop("541-effective-values", i["header"])
        close("EffectiveValuesPopup")

def sidebar_material_gear():
    rows = sorted([n for n in by_text("Prusament PLA") if n.get("rect") and n["rect"][0] > 1200], key=lambda n: n["rect"][1])
    x, y, w, h = rows[0]["rect"]
    mouse("move", x + 20, y + h / 2, frames=3); time.sleep(0.3)
    cand = [n for n in nodes() if "LayoutButton" in n["types"] and n.get("rect") and n["rect"][0] > 1224
            and abs((n["rect"][1] + n["rect"][3] / 2) - (y + h / 2)) < 15 and n["rect"][2] <= 30]
    cand.sort(key=lambda n: n["rect"][0])
    log("531 sidebar material row", R(rows[0]), "small buttons", [(c["id"], R(c)) for c in cand])
    click_node(cand[-1]); time.sleep(1)

def s531():
    rec = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-y", "-f", "x11grab", "-framerate", "10", "-video_size", "1600x1000",
                            "-i", ":99", "-map_metadata", "-1", "-c:v", "libx264", "-pix_fmt", "yuv420p",
                            os.path.join(OUT, "531-material-pinned.mp4")], stdin=subprocess.PIPE)
    time.sleep(1)
    try:
        # 1. Material settings moved left and pinned
        open_material_settings(); time.sleep(1)
        hx, hy, _ = header_point(MS)
        drag(hx, hy, hx - 420, hy + 40); time.sleep(0.3)
        i = info(MS); click(i["pin"][0] + 10, i["pin"][1] + 10); time.sleep(0.5)
        log("531m 1 pinned material settings", rect(MS), opened()); shot("531-6-material-settings-pinned")
        # 2. Print settings opened from the sidebar
        open_ps(); time.sleep(0.5)
        log("531m 2 print settings opened", opened()); shot("531-7-print-settings-opened")
        # Print settings pinned as well, over Material settings
        i = info(PS)
        if i and i["pin"]:
            click(i["pin"][0] + 10, i["pin"][1] + 10); time.sleep(0.5)
        log("531m 2b print settings pinned", opened())
        # 3. Material gear in the sidebar, then Esc
        sidebar_material_gear()
        log("531m 3 sidebar material gear", opened()); shot("531-8-material-gear")
        key("Escape"); time.sleep(0.8)
        log("531m 4 Esc", opened()); shot("531-9-esc")
        # 4. Material settings from Material selection again, then its close button
        if popup(MSEL):
            open_material_settings(); time.sleep(0.8)
            log("531m 5 reopened from Material selection", opened())
            close(MS)
            log("531m 6 close button of Material settings", opened()); shot("531-10-close-button")
        key("Escape"); time.sleep(0.8); log("531m 7 Esc", opened())
        key("Escape"); time.sleep(0.8); log("531m 8 Esc", opened())
        key("Escape"); time.sleep(0.8); log("531m 9 Esc", opened())
    finally:
        time.sleep(1)
        rec.communicate(b"q", timeout=20)

a = App(HOME, files=[HOME + "/cube.stl"])
start_initialized(a)
key("Escape"); time.sleep(0.5)
a.resize_main(1600, 960); time.sleep(1)
for name, fn in (("522", s522), ("541", s541), ("531", s531)):
    section(name, fn)
    key("Escape"); time.sleep(0.3)
a.stop()
