#!/bin/bash
# usage: ev855/mklist2.sh > ev855/list.txt; round 2 variants: the scarf seam along the entire loop with
# a seam gap of -0.2 mm or 15 %, and a 5 mm scarf starting at 50 % of the layer height with -0.2 mm;
# wipe off or on; 2 perimeters.
for m in scarf_cyl.stl cup_h20.stl rbox_r6_h20.stl bridge_cyl.stl; do
  n=${m%.*}
  for w in 0 1; do
    wo=--wipe; [ $w = 0 ] && wo=--no-wipe
    echo "$m ${n}__eneg_w${w}_p2 --scarf-seam-placement everywhere --scarf-seam-entire-loop --seam-gap-distance -0.2 $wo --perimeters 2"
    echo "$m ${n}__e15_w${w}_p2 --scarf-seam-placement everywhere --scarf-seam-entire-loop --seam-gap-distance 15% $wo --perimeters 2"
    echo "$m ${n}__shneg_w${w}_p2 --scarf-seam-placement everywhere --scarf-seam-length 5 --scarf-seam-start-height 50% --seam-gap-distance -0.2 $wo --perimeters 2"
  done
done
