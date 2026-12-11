# Screenshots of #772 on an Original Prusa MK2.5S (no gantry model) with complete_objects and two
# boxes (see make_project.sh): the first one printed at X 95..125, Y 120..150 mm, the second one at
# X 160..180, Y 40..60 mm.
# Each drag shot is taken with the mouse button still down, in the middle of the drag.
import sys, os, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drv import *
os.makedirs(OUT, exist_ok=True)
a = App(os.path.abspath(os.environ["APPHOME"]), files=[os.path.abspath(os.environ["PROJECT"])])
start_initialized(a)

def drag_shot(name, x0, y0, x1, y1):
    click(560, 900); time.sleep(1)
    mouse("move", x0, y0, frames=2)
    mouse("down", x0, y0, frames=2)
    for i in range(1, 13):
        mouse("move", x0 + (x1 - x0) * i / 12, y0 + (y1 - y0) * i / 12, frames=1)
    time.sleep(1)
    mouse("move", x1, y1, frames=3)
    shot(name)
    mouse("up", x1, y1, frames=3); time.sleep(1)
    key("Z", ["ctrl"]); time.sleep(1)

try:
    time.sleep(3)
    key("1"); time.sleep(2)
    click(560, 900); time.sleep(1)
    shot("1-top")
    # Top view of the 250 x 210 mm bed: X at 469 + 2.284 * x px, Y at 730 - 2.286 * y px.
    # The second object (printed after the first one), from X 170, Y 45 mm to X 200, Y 100 mm.
    drag_shot("2-drag-second", 857, 627, 926, 501)
    # The first object (printed before the second one), from X 110, Y 130 mm to X 90, Y 145 mm.
    drag_shot("3-drag-first", 720, 433, 675, 399)
except Exception as e:
    import traceback; traceback.print_exc(); log("ERR", repr(e))
a.stop()
