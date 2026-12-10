import sys
sys.path.insert(0, sys.argv[1])
import gen_corpus as g
box, at = g.box, g.at
lays = {
 # like the #96 bed: tall object in front (smaller Y), short one behind, tall printed first
 "y-tall-front": ("c1", [box("tall", 40, 40, 146, at(86, 82)), box("short", 40, 40, 40, at(182, 156))]),
 # mirrored in Y: tall object behind
 "y-tall-back":  ("c1", [box("tall", 40, 40, 146, at(86, 138)), box("short", 40, 40, 40, at(182, 64))]),
 # same, MK4S (convex slices only up to 32 mm, boxes at 11/12 mm)
 "mk4s-y-tall-front": ("mk4s", [box("tall", 30, 30, 60, at(80, 60)), box("short", 30, 30, 8, at(170, 150))]),
 "mk4s-y-tall-back":  ("mk4s", [box("tall", 30, 30, 60, at(80, 150)), box("short", 30, 30, 8, at(170, 60))]),
 # short pairs on a diagonal, asymmetric convex slices
 "mk4s-diag-a": ("mk4s", [box("A", 20, 20, 10, at(100, 80)), box("B", 20, 20, 10, at(130, 115))]),
 "mk4s-diag-b": ("mk4s", [box("A", 20, 20, 10, at(130, 115)), box("B", 20, 20, 10, at(100, 80))]),
 "mk4s-diag-c": ("mk4s", [box("A", 20, 20, 10, at(100, 115)), box("B", 20, 20, 10, at(130, 80))]),
 "mk4s-diag-d": ("mk4s", [box("A", 20, 20, 10, at(130, 80)), box("B", 20, 20, 10, at(100, 115))]),
}
for name, (pr, objs) in lays.items():
    g.write_3mf(f"{name}.3mf", {"name": name, "printer": pr, "objects": objs, "centre_mixed": False})
    print(name, pr)
