# usage: ex2.sh <model> <tag> [args]: slice with 2.9.7 and the head, 3 runs each, print the labels in header order
M=$1; T=$2; shift 2; O=e778/ex/out-$T; mkdir -p $O; export HOME=$PWD/$O/home; mkdir -p $HOME
for r in 1 2 3; do
  e778/prusa-slicer-297 --no-binary-gcode "$@" --export-gcode $M --output $O/297.$r.gcode > $O/297.$r.log 2>&1 || echo "297 r$r failed"
  build-u26/src/slic3r-app-launcher/slic3r-app-launcher "$@" --export-gcode $M --output $O/head.$r.gcode > $O/head.$r.log 2>&1 || echo "head r$r failed"
done
for b in 297 head; do for r in 1 2 3; do echo "$T $b r$r: $(grep -h "objects_info" $O/$b.$r.gcode | python3 -c '
import sys,json
d=json.loads(sys.stdin.read().split("=",1)[1])
out=[]
for o in d["objects"]:
    xs=[p[0] for p in o["polygon"]]; ys=[p[1] for p in o["polygon"]]
    out.append("%s @%.0f,%.0f" % (o["name"],(min(xs)+max(xs))/2,(min(ys)+max(ys))/2))
print(" | ".join(out))')"; done; done
