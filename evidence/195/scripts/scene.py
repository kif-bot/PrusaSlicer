# Opens the #195 project, selects the object with "Wipe into this object" and records the sidebar
# with the option on and off, and the tooltip of the option. Then selects two objects (the option
# is mixed) and one of them again, and another object without the option.
# With "short" as the third argument, only the object with the option is recorded.
# Usage: scene.py <out> <project.3mf> [short]
import sys, time, json
import gui
out, path = sys.argv[1], sys.argv[2]
time.sleep(3)

def save(name):
    gui.screenshot(f"{out}/{name}.png")
    with open(f"{out}/{name}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")
    json.dump(gui.tree(), open(f"{out}/{name}-tree.json", "w"), indent=1)

save("00-start")
assert gui.click_text("File"), "no File menu"
time.sleep(1)
save("01-file-menu")
print(gui.dialogs([{"kind": "file", "name": "open_file", "paths": [path]}]))
item = next((t for t in gui.texts() if t.startswith("Open project") or t.startswith("Open")), None)
print("menu item", item)
assert item and gui.click_text(item), "no open item"
time.sleep(15)
save("02-opened")
print(json.dumps(gui.api("GET", "/dialogs"), indent=1))

def wheel(delta):
    anchor = gui.find_text("More settings")
    x, y = gui.center(anchor)
    gui.api("POST", "/mouse", {"action": "move", "x": x, "y": y})
    gui.api("POST", "/mouse", {"action": "wheel", "x": x, "y": y, "delta": delta})
    time.sleep(1)

def save_both(name):
    save(name)
    wheel(-20)
    save(name + "-scrolled")
    wheel(20)

def rows(text):
    return sorted((n for n in gui.nodes() if n.get("props", {}).get("text") == text
                   and n.get("rect") and n["rect"][2] > 0 and n["rect"][0] < 400), key=lambda n: n["rect"][1])

def checkbox_right_of(label):
    ly = gui.center(label)[1]
    cands = [n for n in gui.nodes() if any("CheckBox" in t or "Toggle" in t for t in n.get("types", []))
             and n.get("rect") and n["rect"][2] > 0 and abs(gui.center(n)[1] - ly) < 15
             and n["rect"][0] > label["rect"][0]]
    return min(cands, key=lambda n: n["rect"][2] * n["rect"][3]) if cands else None

# Object 1 of the project ("Wipe into this object" on) is the first row of the object list.
gui.click_at(*gui.center(rows("Shape-Cylinder")[0]))
time.sleep(3)
gui.hover(800, 800)
save_both("03-wipe-object")
if len(sys.argv) > 3 and sys.argv[3] == "short":
    sys.exit(0)
label = gui.find_text("Wipe into this object")
print("wipe option shown:", bool(label))
if label:
    box = checkbox_right_of(label)
    print("checkbox", box and box["rect"])
    target = gui.center(box) if box else gui.center(label)
    gui.hover(*target); time.sleep(2)
    save("04-tooltip")
    gui.click_at(*target); time.sleep(2)
    gui.hover(800, 800)
    save_both("05-wipe-off")
    # The note is hidden now, so the checkbox has moved.
    label = gui.find_text("Wipe into this object")
    box = checkbox_right_of(label)
    target = gui.center(box) if box else gui.center(label)
    gui.click_at(*target); time.sleep(2)
    gui.hover(800, 800)
    save_both("06-wipe-on-again")
# Another object without the option.
gui.click_at(*gui.center(rows("Shape-Cylinder")[1]))
time.sleep(3)
gui.hover(800, 800)
save_both("07-other-object")
# Two objects, the option on one only: "Mixed". Then the first object alone again.
gui.click_at(*gui.center(rows("Shape-Cylinder")[0]))
time.sleep(2)
gui.click_at_mods(*gui.center(rows("Shape-Cylinder")[1]), ["shift"])
time.sleep(3)
gui.hover(800, 800)
save("08-two-objects")
gui.click_at(*gui.center(rows("Shape-Cylinder")[0]))
time.sleep(3)
gui.hover(800, 800)
save("09-one-object-again")
