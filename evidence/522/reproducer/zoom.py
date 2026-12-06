# Cut the crops listed in <dir>/crops.json from the full screenshots: python3 -I zoom.py <dir>
import sys, os, json
from PIL import Image
d = sys.argv[1]
for c in json.load(open(os.path.join(d, "crops.json"))):
    x, y, w, h = c["rect"]; p = c["pad"]; s = c["scale"]
    im = Image.open(os.path.join(d, c["name"] + ".png")).convert("RGB")
    box = (max(0, x - p), max(0, y - p), min(im.width, x + w + p), min(im.height, y + h + p))
    z = im.crop(box); z = z.resize((z.width * s, z.height * s), Image.NEAREST)
    z.save(os.path.join(d, c["name"] + "-zoom.png"))
    print(c["name"], box, z.getextrema())
