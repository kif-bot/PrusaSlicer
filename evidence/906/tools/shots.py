# Screenshots of #906 on an Original Prusa MK2.5S (no gantry model) with complete_objects and three
# objects (see make_project.sh): a 20 mm box at X 50..70, Y 110..130 mm, a 20 mm cylinder at
# X 150..170, Y 110..130 mm and a 10 mm box at X 105..115, Y 40..50 mm, printed in this order.
# The "corner" variant has the small box at X 86..96, Y 146..156 mm.
# Each drag shot is taken with the mouse button still down, at the end of the drag.
import sys, os, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drv import *
os.makedirs(OUT, exist_ok=True)
a = App(os.path.abspath(os.environ["APPHOME"]), files=[os.path.abspath(os.environ["PROJECT"])])
start_initialized(a)

# Top view of the 250 x 210 mm bed: X at 469 + 2.284 * x px, Y at 730 - 2.286 * y px.
def px(x, y):
    return 469 + 2.284 * x, 730 - 2.286 * y

def drag_shot(name, start, end):
    x0, y0 = px(*start)
    x1, y1 = px(*end)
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
    if "corner" in os.environ["PROJECT"]:
        # The small box (printed last) at X 86..96, Y 146..156 mm, moved by 1 mm: it stays in the
        # corner of the zone of the check of the 20 mm box, outside its round outline.
        drag_shot("2-drag-last", (91, 151), (92, 152))
    else:
        # The small box (printed last), from X 110, Y 45 mm to X 110, Y 75 mm: the outlines
        # around the box and the cylinder (printed before it).
        drag_shot("2-drag-last", (110, 45), (110, 75))
        # The 20 mm box (printed first), from X 60, Y 120 mm to X 60, Y 70 mm: the reversed
        # outlines around the cylinder and the small box (printed after it).
        drag_shot("3-drag-first", (60, 120), (60, 70))
except Exception as e:
    import traceback; traceback.print_exc(); log("ERR", repr(e))
a.stop()
