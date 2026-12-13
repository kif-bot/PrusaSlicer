#!/bin/bash
# Corpus with the saved launchers, run next to the built launcher so that they find their resources.
# master vs head (the PR) and master vs nits (first commit, must be identical).
cd "$(dirname "$0")/.."
D=build/src/slic3r-app-launcher
for v in master head nits; do cp e266/bin/launcher.$v $D/slic3r-app-launcher.$v; done
mkdir -p e266/logs; rm -rf e266/corpus e266/corpus-nits
bash e266/corpus.sh $D/slic3r-app-launcher.master $D/slic3r-app-launcher.head e266/corpus > e266/logs/corpus.log 2>&1
bash e266/corpus.sh $D/slic3r-app-launcher.master $D/slic3r-app-launcher.nits e266/corpus-nits > e266/logs/corpus-nits.log 2>&1
for c in corpus corpus-nits; do
  echo "$c runs rc=0: $(grep -c 'rc=0' e266/$c/runs.txt), other: $(grep -vc 'rc=0' e266/$c/runs.txt)"
  grep -c 'exit=0' e266/$c/master-e30/runs.txt e266/$c/head-e30/runs.txt
done
echo corpus done
