# Summary of a G-code with relative extrusion distances: the vase settings of its configuration
# block, and per layer whether its extrusions are a spiral (each with a Z, written by the spiral
# vase filter) or flat (no Z).
import sys
keys = ("spiral_vase", "perimeters", "fill_density", "top_solid_layers", "support_material",
        "support_material_enforce_layers", "bottom_solid_layers")
config = {}
layers = []  # [spiral extrusions, flat extrusions]
for line in open(sys.argv[1], errors="replace"):
    if line.startswith(";LAYER_CHANGE"):
        layers.append([0, 0])
        continue
    if line.startswith("; ") and " = " in line:
        k, v = line[2:].rstrip("\n").split(" = ", 1)
        if k in keys:
            config[k] = v
        continue
    if not line.startswith("G1 ") or not layers:
        continue
    words = line.split(";")[0].split()[1:]
    letters = {w[0]: w[1:] for w in words}
    if ("X" in letters or "Y" in letters) and float(letters.get("E", "0") or 0) > 0:
        layers[-1][0 if "Z" in letters else 1] += 1
spiral = [i for i, l in enumerate(layers) if l[0] > 0 and l[1] == 0]
# The last layer is flat in vase mode: the spiral ends on it.
flat_after = [i for i, l in enumerate(layers[:-1]) if spiral and i > spiral[0] and l[1] > 0]
print("   config block: " + " ".join("%s=%s" % (k, config.get(k, "?")) for k in keys))
print("   layers: %d, spiral layers: %d, first spiral layer: %s, flat layers between the first spiral layer and the last layer: %d"
      % (len(layers), len(spiral), spiral[0] if spiral else "-", len(flat_after)))
if flat_after:
    print("   those flat layers: %s" % (flat_after[:12] + (["..."] if len(flat_after) > 12 else [])))
