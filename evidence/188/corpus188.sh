# usage: corpus188.sh <binary> <out-dir>
# Issue projects as they are (bottom interface layers 0), plus standard models with organic support at bottom interface
# layers 0, -1 and 2 and grid support at 2 as a control.
B=$1; O=$2; V=ev25/slice.sh
for m in ev25/m/i2*.3mf ev25/m/i189.3mf ev25/m/i190.3mf ev25/m/i191.3mf; do n=$(basename ${m%.*}); bash $V $B $O $m $n & done; wait
for v in organic:0 organic:-1 organic:2 grid:2; do st=${v%:*}; bi=${v#*:}
  for m in ev25/std/*.obj; do n=$(basename ${m%.*})-$st-b$bi
    bash $V $B $O $m $n --support-material everywhere --support-material-style $st --support-material-interface-layers 2 --support-material-bottom-interface-layers $bi --brim-width 5 --brim-type outer_only &
  done; wait
done
