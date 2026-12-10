# File > Import > Import Config... or Import Config from Project...: a new project with the imported
# configuration, the notification and its report.
# Usage: config.py <out> <menu item> <file> [error]
import sys, time, json
import gui
out, item, path = sys.argv[1], sys.argv[2], sys.argv[3]
expect_error = len(sys.argv) > 4
time.sleep(3)

def save_texts(name):
    with open(f"{out}/{name}.txt", "w") as f:
        f.write("\n".join(gui.texts()) + "\n")

save_texts("00-before")
gui.screenshot(out + "/00-before.png")
assert gui.click_text("File"), "no File menu"
time.sleep(1)
gui.hover(*gui.center(gui.find_text("Import")))
time.sleep(1)
gui.screenshot(out + "/01-file-import-menu.png")
print(gui.dialogs([{"kind": "file", "name": "open_file", "paths": [path]}]))
assert gui.click_text(item), "no item " + item
print(json.dumps(gui.api("GET", "/dialogs"), indent=1))

if expect_error:
    assert gui.wait_text("cannot be used", exact=False, timeout=120) or \
        gui.wait_text("cannot be read", exact=False, timeout=5), "no error"
    time.sleep(2)
    gui.screenshot(out + "/02-error.png")
    save_texts("02-error")
    json.dump(gui.tree(), open(out + "/tree.json", "w"), indent=1)
    print("error scenario done")
    sys.exit(0)

assert gui.wait_text("Imported the configuration of", exact=False, timeout=120), "no notification"
time.sleep(3)
gui.screenshot(out + "/02-new-project-notification.png")
save_texts("02-new-project-notification")
json.dump(gui.tree(), open(out + "/tree-project.json", "w"), indent=1)

if gui.find_text("Show report"):
    assert gui.click_text("Show report")
    assert gui.wait_text("Close", timeout=30)
    time.sleep(1)
    gui.screenshot(out + "/03-report.png")
    save_texts("03-report")
    json.dump(gui.tree(), open(out + "/tree-report.json", "w"), indent=1)
    assert gui.click_text("Close")
    time.sleep(1)
gui.screenshot(out + "/04-after.png")
save_texts("04-after")
print("config scenario done")
