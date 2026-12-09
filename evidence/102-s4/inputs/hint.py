# The report dialog for a data folder whose physical printer kept its password in the password store.
import sys, time
import gui
out = sys.argv[1]
time.sleep(3)
gui.dialogs([{"kind": "file", "name": "open_directory", "paths": ["/tmp/legacy-2.9-stored"]}])
assert gui.click_text("File")
time.sleep(1)
gui.hover(*gui.center(gui.find_text("Import")))
assert gui.click_text("Import Presets from PrusaSlicer 2.9...")
assert gui.wait_text("Import from PrusaSlicer 2.9", timeout=120)
time.sleep(2)
gui.screenshot(out + "/20-report-password-hint.png")
with open(out + "/20-report-password-hint.txt", "w") as f:
    f.write("\n".join(gui.texts()) + "\n")
assert gui.click_text("Cancel")
time.sleep(1)
gui.screenshot(out + "/21-after-cancel.png")
print("hint scenario done")
