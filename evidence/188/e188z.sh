# usage: e188z.sh <binary> <out-dir>: roof_on_block with organic support, contact distances 0, bottom interface layers -1, 0, 2
B=$1; O=$2; V=ev25/slice.sh; M=ev25/std/roof_on_block.obj
for bi in -1 0 2; do
  bash $V $B $O $M robz-organic-b$bi --support-material everywhere --support-material-style organic --support-material-interface-layers 2 --support-material-bottom-interface-layers $bi --support-material-contact-distance 0 --support-material-bottom-contact-distance 0 --layer-height 0.2 &
  bash $V $B $O $M robz-grid-b$bi --support-material everywhere --support-material-style grid --support-material-interface-layers 2 --support-material-bottom-interface-layers $bi --support-material-contact-distance 0 --support-material-bottom-contact-distance 0 --layer-height 0.2 &
done; wait
