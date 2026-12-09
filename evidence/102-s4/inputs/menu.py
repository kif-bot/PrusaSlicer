# File > Import: the items of the menu.
import sys, time, json
import gui
out = sys.argv[1]
time.sleep(3)
gui.screenshot(out + "/main.png")
assert gui.click_text("File"), "no File menu"
time.sleep(1)
n = gui.find_text("Import")
assert n, "no Import item"
gui.hover(*gui.center(n))
time.sleep(1)
gui.screenshot(out + "/file-import-menu.png")
texts = gui.texts()
json.dump(gui.tree(), open(out + "/tree.json", "w"), indent=1)
items = ["Import STL/3MF", "Import ZIP archive", "Import Config Bundle...", "Import Presets from PrusaSlicer 2.9..."]
with open(out + "/menu-items.txt", "w") as f:
    for item in items:
        f.write(f"{item}: {'present' if item in texts else 'absent'}\n")
print(open(out + "/menu-items.txt").read())
