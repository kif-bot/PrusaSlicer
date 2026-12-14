# Usage: python3 -B compare.py <evidence dir> <shot>...: crops the bed of before/<shot>.png and
# after/<shot>.png and writes compare-<shot>.png, before (left), after (right), without metadata.
import sys
from PIL import Image
root = sys.argv[1]
box = (455, 215, 1055, 785)
for shot in sys.argv[2:]:
    before = Image.open(f"{root}/before/{shot}.png").convert("RGB").crop(box)
    after = Image.open(f"{root}/after/{shot}.png").convert("RGB").crop(box)
    out = Image.new("RGB", (before.width + after.width + 10, before.height), (32, 32, 32))
    out.paste(before, (0, 0))
    out.paste(after, (before.width + 10, 0))
    out.save(f"{root}/compare-{shot}.png", optimize=True)
