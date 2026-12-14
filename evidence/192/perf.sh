# Perf gate for PR #826 on reserved cores: master-swapped base vs PR, 5 alternating runs, wall, CPU time and peak RSS.
# Models: see the header of perf.txt (mkgrid.py arguments). Paths: /c/build is the build directory, ev25/ holds the models.
set -u; B=/c/build; R=/c/r826; D=$B/src/slic3r-app-launcher; rm -f $R/DONE3
P=$R/perf2; rm -rf $P; mkdir -p $P; echo "model style run variant wall_s cpu_s maxrss_kb rc" > $R/perf2.txt
for m in g5c g5o g10o; do for st in grid snug; do for r in 1 2 3 4 5; do
  if [ $((r % 2)) = 1 ]; then order="base pr"; else order="pr base"; fi
  for v in $order; do H=$P/home-$v; mkdir -p $H
    HOME=$H python3 -B ev25/tm2.py $P/t $P/$m-$st-$v-$r.log $D/s-$v --support-material everywhere --support-material-style $st --export-gcode ev25/$m.3mf --output $P/$m-$st-$v-$r.gcode; rc=$?
    echo "$m $st $r $v $(cat $P/t) $rc" >> $R/perf2.txt
  done; done; done; done
nproc; cat $R/perf2.txt; touch $R/DONE3
