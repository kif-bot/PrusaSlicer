# usage: rep.sh <binary> <out-dir> <runs> <name> <model> [cli args...]: slice one input <runs> times, 4 at a time
B=$1; O=$2; N=$3; NAME=$4; M=$5; shift 5
mkdir -p "$O"
for r in $(seq 1 $N); do
  ( export HOME=$PWD/$O/home-$NAME-$r; mkdir -p "$HOME"
    timeout 1800 "$B" "$@" --export-gcode "$M" --output "$O/$NAME-$r.gcode" > "$O/$NAME-$r.log" 2>&1; echo "== $NAME-$r rc=$?" ) &
  if (( r % 4 == 0 )); then wait; fi
done
wait
