# Screenshots of #699 r1 on a CORE One with complete_objects, three tall boxes printed first and a
# short one printed last (see make_project.sh, variant multi). Dragging the short one shows the
# zones of the three tall ones under one fill.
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
    shot("4-multi-top")
    # The short object (printed last), from X 170, Y 50 mm to X 200, Y 30 mm.
    drag_shot("5-multi-drag-short", 857, 645, 926, 691)
except Exception as e:
    import traceback; traceback.print_exc(); log("ERR", repr(e))
a.stop()
