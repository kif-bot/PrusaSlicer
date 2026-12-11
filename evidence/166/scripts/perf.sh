#!/bin/bash
# usage: perf.sh <master launcher> <head launcher>: 3 alternating runs; corpus.sh records wall time and peak RSS
for r in 1 2 3; do
  bash corpus.sh "$1" perf-master-$r i173-nofuzzy i171 i168 i166
  bash corpus.sh "$2" perf-head-$r i173-nofuzzy i171 i168 i166
done
