#!/bin/bash
# Usage: s4-center.sh <launcher binary>. A tall and a low box merged, with --center 50,50, exported
# as a 3MF and sliced in one run with --complete-objects. Prints the build item transforms of the
# 3MF (a 3x4 matrix; its last three numbers are the translation X, Y, Z of the item) and the object
# order of the G-code.
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
W=$(mktemp -d); export HOME=$W/home; mkdir -p $HOME; cd $W
python3 - <<'PY'
def box(name, sx, sy, sz):
    v=[(0,0,0),(sx,0,0),(sx,sy,0),(0,sy,0),(0,0,sz),(sx,0,sz),(sx,sy,sz),(0,sy,sz)]
    f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
    with open(name,"w") as o:
        o.write("solid box\n")
        for a,b,c in f:
            o.write(" facet normal 0 0 0\n  outer loop\n")
            for i in (a,b,c): o.write("   vertex %g %g %g\n"%v[i])
            o.write("  endloop\n endfacet\n")
        o.write("endsolid box\n")
box("tall.stl",20,20,180); box("low.stl",20,20,5)
PY
mkdir out
echo "\$ prusa-slicer <CORE One profiles> --complete-objects --merge --center 50,50 --export-3mf --export-gcode --gcode-label-objects octoprint -o out tall.stl low.stl"
"$BIN" --printer-profile "Prusa CORE One & One+ 0.4 HF" --print-profile "0.20mm BALANCED @COREONE 0.4HF" --material-profile "Prusament PLA @COREONE HF0.4@COREONE 0.4" --complete-objects --merge --center 50,50 --export-3mf --export-gcode --gcode-label-objects octoprint -o out --loglevel 1 tall.stl low.stl 2>&1 | grep -v "^\[" | sed "s|$W/||g"
echo "exit code: ${PIPESTATUS[0]}"
echo "files in out/: $(ls out | tr '\n' ' ')"
for f in out/*.3mf; do
    echo "build items of $(basename "$f"):"
    unzip -p "$f" 3D/3dmodel.model | grep -o '<item [^>]*>' | grep -o 'transform="[^"]*"' | sed 's/^/  /'
done
for f in out/*.gcode; do
    [ -f "$f" ] || continue
    echo "objects in G-code order:"
    sed -n '/^;LAYER_CHANGE/,$p' "$f" | grep "^; printing object" | uniq | sed 's/^/  /'
done
rm -rf $W
