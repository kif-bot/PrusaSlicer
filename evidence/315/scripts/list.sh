#!/bin/bash
# usage: e315/list.sh > e315/list.txt; every model in aligned, nearest, rear and random, plus scarf and staggered variants
for spec in "bridge_cyl.stl core" "bridge_arch.stl core" "bridge_box.stl core" "window_box.stl core" "shelf.stl core" "tplate.stl core" \
            "box_h20.stl core" "box_h30.stl core" "cup_h20.stl core" "cup_h30.stl core" "lidbox_h20.stl core" "lidbox_h30.stl core" \
            "scarf_cyl.stl core" "scarf_box.stl core" "painted_cyl.3mf core" "unpainted_cyl.3mf core" \
            "i166.3mf proj" "i167.3mf proj" "i168.3mf proj" "i169.3mf proj" "i171.3mf proj" "i172.3mf proj" "i173.3mf proj"; do
  set -- $spec
  for mode in aligned nearest rear random; do echo "$1 ${1%.*}_$mode $2 --seam-position $mode"; done
done
echo "bridge_cyl.stl bridge_cyl_aligned_scarf core --seam-position aligned --scarf-seam-placement everywhere"
echo "bridge_cyl.stl bridge_cyl_aligned_stag core --seam-position aligned --staggered-inner-seams"
echo "window_box.stl window_box_nearest_scarf core --seam-position nearest --scarf-seam-placement everywhere"
echo "i167.3mf i167_aligned_scarf proj --seam-position aligned --scarf-seam-placement everywhere"
