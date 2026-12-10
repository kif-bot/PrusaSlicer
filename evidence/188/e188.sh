# usage: e188.sh <binary> <out-dir>: roof_on_block with organic and grid support, bottom interface layers -1, 0, 2
B=$1; O=$2; V=ev25/slice.sh; M=ev25/std/roof_on_block.obj
for st in organic grid; do
  for bi in -1 0 2; do
    bash $V $B $O $M rob-$st-b$bi --support-material everywhere --support-material-style $st --support-material-interface-layers 2 --support-material-bottom-interface-layers $bi --support-material-contact-distance 0.2 --support-material-bottom-contact-distance 0.2 --layer-height 0.2 &
  done
done; wait
