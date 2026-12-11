#!/bin/bash
# E19 experiment: slice with the patched 3.0 build (environment overrides, see e19_experiment.patch).
# base: no override; merge: E19_MERGE=0.05 (merge widths within 0.05 mm into one path, as Classic gap fill);
# res: E19_RES=0.1 E19_DEV=0.0125 (Arachne input/output simplification at the G-code resolution scale); both: both.
L="$1"
for v in base merge res both; do
  ( case $v in
      merge) export E19_MERGE=0.05;;
      res) export E19_RES=0.1 E19_DEV=0.0125;;
      both) export E19_MERGE=0.05 E19_RES=0.1 E19_DEV=0.0125;;
    esac
    grep "^x${v}_" scripts/cases_xexp.txt > out30/cases_$v.txt
    GENS=arachne CASES=out30/cases_$v.txt ONLY=x$v ./scripts/run30.sh "$L" )
done
echo "==> runxexp done"
