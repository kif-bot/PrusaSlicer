# Screenshots of #98: the print order numbers, the clearance outline in the middle of a mouse
# drag (the mouse button is still down) and the arrange dialog, on a CORE One with
# complete_objects and three objects (A, C, B in the model order).
import sys, os, json, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drv import *
os.makedirs(OUT, exist_ok=True)
HOME = os.path.abspath(os.environ.get("APPHOME", ".apphome"))
PROJECT = os.path.abspath(os.environ["PROJECT"])
a = App(HOME, files=[PROJECT])
start_initialized(a)
try:
    time.sleep(3)
    key("1"); time.sleep(2)
    # Click the empty bed to clear the selection.
    click(560, 680); time.sleep(1)
    shot("1-numbers")

    # Drag C (printed 2nd) up and left; take the shot with the button still down.
    x0, y0, x1, y1 = 700, 452, 640, 330
    mouse("move", x0, y0, frames=2)
    mouse("down", x0, y0, frames=2)
    for i in range(1, 13):
        mouse("move", x0 + (x1 - x0) * i / 12, y0 + (y1 - y0) * i / 12, frames=1)
    time.sleep(1)
    mouse("move", x1, y1, frames=3)
    shot("2-drag-middle-object")
    mouse("up", x1, y1, frames=3); time.sleep(1)
    shot("3-after-drag")
    key("Z", ["ctrl"]); time.sleep(1)

    # Drag B (printed last): A and C are printed before it.
    click(560, 680); time.sleep(1)
    x0, y0, x1, y1 = 823, 445, 900, 330
    mouse("move", x0, y0, frames=2)
    mouse("down", x0, y0, frames=2)
    for i in range(1, 13):
        mouse("move", x0 + (x1 - x0) * i / 12, y0 + (y1 - y0) * i / 12, frames=1)
    time.sleep(1)
    mouse("move", x1, y1, frames=3)
    shot("4-drag-last-object")
    mouse("up", x1, y1, frames=3); time.sleep(1)
    key("Z", ["ctrl"]); time.sleep(1)

    click(560, 680); time.sleep(1)
    key("Q"); time.sleep(2)
    shot("5-arrange-dialog")
    save_tree("5-arrange-tree")
    key("Escape"); time.sleep(1)

    # Ctrl+N in the middle of a drag of C, then back to the first project.
    click(560, 680); time.sleep(1)
    x0, y0, x1, y1 = 700, 452, 640, 330
    mouse("move", x0, y0, frames=2)
    mouse("down", x0, y0, frames=2)
    for i in range(1, 13):
        mouse("move", x0 + (x1 - x0) * i / 12, y0 + (y1 - y0) * i / 12, frames=1)
    time.sleep(1)
    mouse("move", x1, y1, frames=3)
    shot("6-drag-before-new-project")
    key("N", ["ctrl"]); time.sleep(3)
    shot("7-new-project-during-drag")
    mouse("up", x1, y1, frames=3); time.sleep(1)
    click(343, 18); time.sleep(3)
    mouse("move", 1100, 800, frames=3)
    shot("8-back-to-first-project")
except Exception as e:
    import traceback; traceback.print_exc(); log("ERR", repr(e))
a.stop()
