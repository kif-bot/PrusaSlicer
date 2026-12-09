# File > Import > Import Presets from PrusaSlicer 2.9...: the report dialog, the import, the notification.
import sys, time, json
import gui
out = sys.argv[1]
src = sys.argv[2] if len(sys.argv) > 2 else "/tmp/legacy-2.9"
time.sleep(3)

def save_texts(name):
    with open(f"{out}/{name}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

# The menu, with the new items.
assert gui.click_text("File"), "no File menu"
time.sleep(1)
gui.hover(*gui.center(gui.find_text("Import")))
time.sleep(1)
gui.screenshot(out + "/01-file-import-menu.png")

# The folder picker answers with the copy of the 2.9 data folder.
print(gui.dialogs([{"kind": "file", "name": "open_directory", "paths": [src]}]))
assert gui.click_text("Import Presets from PrusaSlicer 2.9..."), "no import item"
assert gui.wait_text("Import from PrusaSlicer 2.9", timeout=120), "no report dialog"
time.sleep(2)
gui.screenshot(out + "/02-report-dialog.png")
save_texts("02-report-dialog")
json.dump(gui.tree(), open(out + "/tree-dialog.json", "w"), indent=1)
print(json.dumps(gui.api("GET", "/dialogs"), indent=1))

assert gui.click_text("Only problems"), "no filter"
time.sleep(1)
gui.screenshot(out + "/03-report-only-problems.png")
save_texts("03-report-only-problems")

assert gui.click_text("Import"), "no Import button"
assert gui.wait_text("from PrusaSlicer 2.9", exact=False, timeout=120)
deadline = time.time() + 120
while time.time() < deadline and not gui.find_text("Show report"):
    time.sleep(0.5)
time.sleep(2)
gui.screenshot(out + "/04-notification.png")
save_texts("04-notification")

assert gui.click_text("Show report"), "no Show report button"
assert gui.wait_text("Close", timeout=30)
time.sleep(1)
gui.screenshot(out + "/05-result-report.png")
save_texts("05-result-report")
assert gui.click_text("Close")
time.sleep(1)
gui.screenshot(out + "/06-after-close.png")
json.dump(gui.tree(), open(out + "/tree.json", "w"), indent=1)
print("import scenario done")
