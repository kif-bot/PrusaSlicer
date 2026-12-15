# Job only, never committed: add a stderr line to traverse_loops_classic() for each sibling set of mixed
# depths (the only case in which S5 changes the order). Usage: python3 -B s5dbg.py PerimeterGenerator.cpp
import sys
p = sys.argv[1]; s = open(p).read()
anchor = "    depths.erase(std::unique(depths.begin(), depths.end()), depths.end());\n"
assert s.count(anchor) == 1
dbg = anchor + (
    "    if (depths.size() > 1) {\n"
    "        int holes = 0, contours = 0;\n"
    "        for (size_t idx = 0; idx < loops.size(); ++idx)\n"
    "            if (loops[idx].depth != depths.front()) (loops[idx].is_contour ? contours : holes) += 1;\n"
    "        fprintf(stderr, \"S5MIX layer %d depths %d..%d shallower holes %d contours %d\\n\", int(params.layer_id), int(depths.front()), int(depths.back()), holes, contours);\n"
    "    }\n")
s = s.replace(anchor, dbg).replace('#include <cassert>\n', '#include <cassert>\n#include <cstdio>\n', 1)
open(p, 'w').write(s)
