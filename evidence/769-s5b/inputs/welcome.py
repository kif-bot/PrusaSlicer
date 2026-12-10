# The welcome dialog of a new profile, and the offer to import the presets of PrusaSlicer 2.x.
# Usage: welcome.py <out> <name> [import <folder> | dismiss]
#   (no action): screenshot and texts of the welcome dialog only.
#   import: answers the folder dialog with <folder>, clicks the import button of the offer, records
#           the dialog the click opened and the screen after it.
#   dismiss: clicks "Don't show again".
import json, sys, time
import gui
out, name = sys.argv[1], sys.argv[2]
action = sys.argv[3] if len(sys.argv) > 3 else ""
BUTTON = "Import presets from PrusaSlicer 2.x..."

def save_texts(path):
    with open(path, "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

assert gui.wait_text("Get started", timeout=120), "no welcome dialog"
time.sleep(3)
gui.screenshot(f"{out}/{name}-01-welcome.png")
save_texts(f"{out}/{name}-01-welcome.txt")
offered = gui.find_text(BUTTON) is not None
print("offer shown:", offered)

if action == "import":
    folder = sys.argv[4]
    gui.api("DELETE", "/dialogs")
    print(gui.dialogs([{"kind": "file", "paths": [folder]}]))
    assert gui.click_text(BUTTON), "no import button"
    time.sleep(1)
    dialogs = gui.api("GET", "/dialogs")
    json.dump(dialogs, open(f"{out}/{name}-02-dialogs.json", "w"), indent=1)
    print(json.dumps(dialogs, indent=1))
    # The report cannot open over the welcome dialog: the plan waits in a notification.
    gui.wait_text("ready to import", exact=False, timeout=120)
    time.sleep(2)
    gui.screenshot(f"{out}/{name}-02-after-click.png")
    save_texts(f"{out}/{name}-02-after-click.txt")
elif action == "dismiss":
    assert gui.click_text("Don't show again"), "no dismiss button"
    time.sleep(2)
    gui.screenshot(f"{out}/{name}-02-dismissed.png")
    save_texts(f"{out}/{name}-02-dismissed.txt")
    print("offer shown after dismiss:", gui.find_text(BUTTON) is not None)
