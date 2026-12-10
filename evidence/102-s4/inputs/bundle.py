# File > Import > Import Config Bundle...: the plan dialog, Import, the result notification and report.
import sys, time, json
import gui
out = sys.argv[1]
src = sys.argv[2] if len(sys.argv) > 2 else "/tmp/legacy-2.9-bundle.ini"
time.sleep(3)

def save_texts(name):
    with open(f"{out}/{name}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

assert gui.click_text("File"), "no File menu"
time.sleep(1)
gui.hover(*gui.center(gui.find_text("Import")))
time.sleep(1)
gui.screenshot(out + "/01-file-import-menu.png")

# The file dialog answers with the copy of the bundle.
print(gui.dialogs([{"kind": "file", "name": "open_file", "paths": [src]}]))
assert gui.click_text("Import Config Bundle..."), "no import item"
assert gui.wait_text("Import from PrusaSlicer 2.9", timeout=120), "no report dialog"
time.sleep(2)
gui.screenshot(out + "/02-plan-dialog.png")
save_texts("02-plan-dialog")

assert gui.click_text("Import"), "no Import button"
deadline = time.time() + 120
while time.time() < deadline and not gui.find_text("Show report"):
    time.sleep(0.5)
assert gui.find_text("Show report"), "no result notification"
time.sleep(2)
gui.screenshot(out + "/03-notification.png")
save_texts("03-notification")

assert gui.click_text("Show report"), "no Show report button"
assert gui.wait_text("Close", timeout=30)
time.sleep(1)
gui.screenshot(out + "/04-result-report.png")
save_texts("04-result-report")
assert gui.click_text("Close")
time.sleep(1)
print("bundle scenario done")
