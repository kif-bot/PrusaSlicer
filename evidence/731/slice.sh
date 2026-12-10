# usage: slice.sh <binary> <out-dir> <model> [name] [extra cli args...]
B=$1; OUT=$2; M=$3; N=${4:-$(basename "${M%.*}")}; shift 4 2>/dev/null || shift $#
mkdir -p "$OUT"; export HOME=$PWD/$OUT/home-$N; mkdir -p "$HOME"
timeout 1800 "$B" "$@" --export-gcode "$M" --output "$OUT/$N.gcode" > "$OUT/$N.log" 2>&1; echo "== $N rc=$?"
