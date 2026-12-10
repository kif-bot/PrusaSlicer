# The welcome dialog of a new profile, and the offer to import the presets of PrusaSlicer 2.x.
# Usage: welcome.py <out> <name> [import <folder> | dismiss]
#   (no action): screenshot and texts of the welcome dialog only.
#   import: answers the folder dialog with <folder> in advance, clicks the import button of the
#           offer, records that no dialog opened, finishes the welcome dialog (offline, the second
#           printer tile, Save, Finish), then records the folder dialog and the report of the
#           import, and imports.
#   dismiss: clicks "Don't show again".
import json, sys, time
import gui
out, name = sys.argv[1], sys.argv[2]
action = sys.argv[3] if len(sys.argv) > 3 else ""
BUTTON = "Import presets from PrusaSlicer 2.x..."

def save(step):
    gui.screenshot(f"{out}/{name}-{step}.png")
    with open(f"{out}/{name}-{step}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

def save_dialogs(step):
    dialogs = gui.api("GET", "/dialogs")
    json.dump(dialogs, open(f"{out}/{name}-{step}-dialogs.json", "w"), indent=1)
    print(step, json.dumps(dialogs), flush=True)
    return dialogs

def press(x, y):
    gui.api("POST", "/mouse", {"action": "move", "x": x, "y": y})
    time.sleep(1)
    gui.api("POST", "/mouse", {"action": "down", "x": x, "y": y})
    time.sleep(0.3)
    gui.api("POST", "/mouse", {"action": "up", "x": x, "y": y})
    time.sleep(2)

def click_class(cls, index):
    found = [n for n in gui.nodes() if n.get("class") == cls and n.get("rect") and n["rect"][2] > 0]
    assert len(found) > index, f"no {cls} {index}"
    press(*gui.center(found[index]))

def click(text, **kw):
    assert gui.click_text(text, **kw), "cannot click " + text
    time.sleep(2)

assert gui.wait_text("Get started", timeout=120), "no welcome dialog"
time.sleep(3)
save("01-welcome")
offered = gui.find_text(BUTTON) is not None
print("offer shown:", offered, flush=True)

if action == "import":
    folder = sys.argv[4]
    gui.api("DELETE", "/dialogs")
    gui.dialogs([{"kind": "file", "paths": [folder]}])
    click(BUTTON)
    save("02-requested")
    log = save_dialogs("02")["log"]
    print("dialogs opened by the click:", len(log), flush=True)
    # Finish the welcome dialog: offline, a printer, Finish.
    click("Get started")
    click("Offline (restricted", exact=False)
    click("Continue")
    click("Choose a printer")
    click_class("PrinterTile", 2)
    click("Save")
    save("03-printer-added")
    click("Finish")
    assert gui.wait_text("Import from PrusaSlicer 2.9", timeout=180), "no report"
    time.sleep(2)
    save("04-report")
    save_dialogs("04")
    click("Import")
    gui.wait_text("Show report", timeout=120)
    time.sleep(2)
    save("05-imported")
elif action == "dismiss":
    click("Don't show again")
    save("02-dismissed")
    print("offer shown after dismiss:", gui.find_text(BUTTON) is not None, flush=True)
