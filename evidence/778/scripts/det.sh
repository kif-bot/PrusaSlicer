# usage: det.sh <out-dir> <runs> [names...]: slice each model in e778/m <runs> times with the launcher of build-u26
O=$1; R=$2; shift 2; mkdir -p $O
L=$PWD/build-u26/src/slic3r-app-launcher/slic3r-app-launcher
P=(--printer-profile "Prusa XL 2T 0.4, 0.4" --print-profile 0.20mm --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --tool-print-profile "0.20mm STRUCTURAL @XL 0.4" --material-profile "Generic PLA@XL 0.4" --material-profile "Generic PLA@XL 0.4" --no-wipe-tower --skirts 0)
one() { m=$1; r=$2; n=$(basename "${m%.*}"); export HOME=$PWD/$O/home-$n-$r; mkdir -p $HOME
  if [ "${m##*.}" = 3mf ] && timeout 1800 $L --export-gcode "$m" --output $O/$n.$r.gcode > $O/$n.$r.log 2>&1; then return; fi
  timeout 1800 $L "${P[@]}" --export-gcode "$m" --output $O/$n.$r.gcode > $O/$n.$r.log 2>&1 || echo "== $n.$r FAILED"; }
names=("$@"); [ ${#names[@]} = 0 ] && names=($(ls e778/m))
for r in $(seq 1 $R); do for m in "${names[@]}"; do one e778/m/$m $r & done; wait; done
strip() { grep -v '^; generated\|"time"\|config_id\|"id"\|^; .*time\b' "$1"; }
for g in $O/*.1.gcode; do b=${g%.1.gcode}; n=$(basename $b); s="$n:"; for r in $(seq 2 $R); do s="$s r1-vs-r$r=$(diff <(strip $g) <(strip $b.$r.gcode) | grep -c '^[<>]')"; done; echo "$s"; done
