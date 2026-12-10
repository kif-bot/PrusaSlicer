# master run 1 vs head run 1, per project
f() { grep -v '^; generated\|"time"\|config_id\|"id"' "$1"; }
g() { f "$1" | grep -v '^M486\|^; objects_info\|^; printing object\|^; stop printing object'; }
echo "project | changed lines | changed lines that are not labels | layers with other geometry"
for a in det-master/*.1.gcode; do n=$(basename ${a%.1.gcode}); b=det-head/$n.1.gcode
  d=$(python3 e778/difflayers.py $a $b)
  echo "$n | $(diff <(f $a) <(f $b) | grep -c '^[<>]') | $(diff <(g $a) <(g $b) | grep -c '^[<>]') | $(echo "$d" | grep -oE '^[0-9]+ differing' | cut -d' ' -f1) of $(echo "$d" | head -1 | cut -d' ' -f2)"
done
