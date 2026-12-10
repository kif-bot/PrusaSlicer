# Reports what a --save JSON holds for the vase settings: the plain print value and any macro layer.
import json, sys
c = json.load(open(sys.argv[1]))
conf = c.get("configuration", c)
pv = conf.get("print_settings", {})
print("   print_settings: spiral_vase=%s perimeters=%s fill_density=%s top_solid_layers=%s support_material=%s" % tuple(
    pv.get(k) for k in ("spiral_vase", "perimeters", "fill_density", "top_solid_layers", "support_material")))
def find(o, path=""):
    if isinstance(o, dict):
        for k, v in o.items():
            p = path + "/" + k
            if "macro" in k.lower() or "vase" in k.lower() or "layer_override" in k.lower():
                print("   key %s = %s" % (p, json.dumps(v)[:300]))
            find(v, p)
    elif isinstance(o, list):
        for i, v in enumerate(o):
            find(v, "%s[%d]" % (path, i))
find(c)
print("   top-level keys: %s; configuration keys: %s" % (list(c.keys()), list(conf.keys()) if isinstance(conf, dict) else "-"))
