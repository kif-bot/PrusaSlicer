# File > Export: the menu, Export Config... into a file, into a folder which does not exist, and Ctrl+E.
# Usage: export.py <out> <before|after> <export folder>
import sys, time, json, os
import gui
out, mode, folder = sys.argv[1], sys.argv[2], sys.argv[3]
time.sleep(3)

def save_texts(name):
    with open(f"{out}/{name}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

def open_export_menu():
    assert gui.click_text("File"), "no File menu"
    time.sleep(1)
    n = gui.find_text("Export")
    assert n, "no Export item"
    gui.hover(*gui.center(n))
    time.sleep(1)

open_export_menu()
gui.screenshot(out + "/01-file-export-menu.png")
texts = gui.texts()
with open(out + "/menu-items.txt", "w") as f:
    f.write("Export Config...: " + ("present" if "Export Config..." in texts else "absent") + "\n")
    f.write("Ctrl+E: " + ("present" if any("Ctrl+E" in t for t in texts) else "absent") + "\n")
print(open(out + "/menu-items.txt").read())
if mode == "before":
    sys.exit(0)

# Export Config... into a new file.
exported = folder + "/exported.json"
print(gui.dialogs([{"kind": "file", "paths": [exported]}]))
assert gui.click_text("Export Config..."), "no Export Config item"
assert gui.wait_text("Configuration exported", timeout=60), "no notification"
time.sleep(1)
gui.screenshot(out + "/02-exported-notification.png")
save_texts("02-exported-notification")
json.dump(gui.api("GET", "/dialogs"), open(out + "/02-dialogs.json", "w"), indent=1)
assert os.path.isfile(exported), "no exported file"

# Export Config... into a folder which does not exist.
print(gui.dialogs([{"kind": "file", "paths": [folder + "/missing-folder/config.json"]}]))
open_export_menu()
assert gui.click_text("Export Config..."), "no Export Config item"
assert gui.wait_text("Export failed", timeout=60), "no error notification"
time.sleep(1)
gui.screenshot(out + "/03-error-notification.png")
save_texts("03-error-notification")

# Ctrl+E.
by_shortcut = folder + "/exported-ctrl-e.json"
print(gui.dialogs([{"kind": "file", "paths": [by_shortcut]}]))
gui.api("POST", "/key", {"action": "down", "key": "e", "mods": ["ctrl"]})
gui.api("POST", "/key", {"action": "up", "key": "e", "mods": ["ctrl"]})
deadline = time.time() + 30
while time.time() < deadline and not os.path.isfile(by_shortcut):
    time.sleep(0.5)
with open(out + "/04-ctrl-e.txt", "w") as f:
    f.write("Ctrl+E wrote a file: " + ("yes" if os.path.isfile(by_shortcut) else "no") + "\n")
print(open(out + "/04-ctrl-e.txt").read())
print("export scenario done")
