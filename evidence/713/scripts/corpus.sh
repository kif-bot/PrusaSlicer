# usage: corpus.sh <binary> <out-dir> <runs>: repeat-slice the #713 inputs
B=$1; O=$2; N=$3; A="--support-material everywhere --brim-width 5 --brim-type outer_only"
for st in grid snug; do
  bash ev713/rep.sh $B $O $N overhang-$st ev713/m/overhang.obj $A --support-material-style $st >/dev/null
  bash ev713/rep.sh $B $O $N A_upsidedown-$st ev713/m/A_upsidedown.obj $A --support-material-style $st >/dev/null
done
for m in i230 i234 i236; do bash ev713/rep.sh $B $O $N issue-$m ev713/m/$m.3mf >/dev/null; done
python3 ev713/runhash.py $O/*.gcode | awk '{n=$1; sub(/-[0-9]+\.gcode$/,"",n); print n, $5, $7, $9}' | sort | uniq -c
