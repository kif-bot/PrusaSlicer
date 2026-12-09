# After a restart: the imported presets and the physical printer.
import sys, time, json
import gui
out = sys.argv[1]
time.sleep(5)

def save(name):
    gui.screenshot(f"{out}/{name}.png")
    with open(f"{out}/{name}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

save("10-restart-main")
json.dump(gui.tree(), open(out + "/tree-restart.json", "w"), indent=1)

# The printer of the bed: the list of printers.
n = gui.find_text("Prusa CORE One & One+ & One+ (Gen2)") or gui.find_text("Prusa CORE One", exact=False)
gui.click_at(*gui.center(n))
time.sleep(2)
save("11-printer-card")
json.dump(gui.tree(), open(out + "/tree-printer-card.json", "w"), indent=1)

# Select the imported physical printer for the bed.
assert gui.click_text("My MK3S Link"), "no physical printer"
time.sleep(3)
gui.hover(800, 900)
save("12-physical-printer-selected")

# The print presets of the printer, scrolled to the end of the list (the user presets).
n = gui.find_text("Print preset")
r = n["rect"]
cx, cy = r[0] + r[2] + 60, r[1] + r[3] / 2
gui.click_at(cx, cy)
time.sleep(1)
for i in range(30):
    gui.api("POST", "/mouse", {"action": "wheel", "x": cx, "y": cy + 100, "delta": -3})
    time.sleep(0.1)
time.sleep(1)
save("13-print-presets")
gui.click_at(800, 950)
time.sleep(1)

# The filaments of the printer, searched for "My".
n = gui.find_text("Prusament PLA")
gui.click_at(*gui.center(n))
time.sleep(2)
# The search field is below the tabs of the list (its placeholder is not in the tree).
tab = gui.find_text("Profiles")
assert tab, "no filament list"
tx, ty = gui.center(tab)
gui.click_at(tx + 60, ty + 77)
gui.api("POST", "/text", {"text": "My"})
time.sleep(2)
save("14-filaments")
print("restart scenario done")
