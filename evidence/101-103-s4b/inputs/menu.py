# File > Import: the items of the menu.
import sys, time, json
import gui
out = sys.argv[1]
time.sleep(3)
assert gui.click_text("File"), "no File menu"
time.sleep(1)
n = gui.find_text("Import")
assert n, "no Import item"
gui.hover(*gui.center(n))
time.sleep(1)
gui.screenshot(out + "/file-import-menu.png")
texts = gui.texts()
json.dump(gui.tree(), open(out + "/tree.json", "w"), indent=1)
items = ["Import Config...", "Import Config from Project...", "Import Config Bundle...",
         "Import Presets from PrusaSlicer 2.9..."]
with open(out + "/menu-items.txt", "w") as f:
    for item in items:
        f.write(f"{item}: {'present' if item in texts else 'absent'}\n")
    f.write("Ctrl+L: " + ("present" if any("Ctrl+L" in t for t in texts) else "absent") + "\n")
print(open(out + "/menu-items.txt").read())
