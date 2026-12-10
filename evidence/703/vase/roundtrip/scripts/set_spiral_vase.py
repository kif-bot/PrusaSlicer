# Sets spiral_vase = 1 in the print values of a configuration saved with --save.
import json, sys
config = json.load(open(sys.argv[1]))
print_values = config["configuration"]["print_settings"]
print_values["spiral_vase"] = True
json.dump(config, open(sys.argv[2], "w"), indent=1)
print("print values: perimeters=%s fill_density=%s top_solid_layers=%s support_material=%s" % tuple(
    print_values.get(k) for k in ("perimeters", "fill_density", "top_solid_layers", "support_material")))
