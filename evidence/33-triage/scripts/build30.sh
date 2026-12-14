#!/bin/bash
# 3.0 (fork master): build the CLI launcher and the algorithms tests into /build,
# run the kernel reproducers and every generated case,
# each run bounded in time and address space. Run from the repository root with e33/ = this folder.
set -u
JOBS=${JOBS:-8}
PREFIX=${PREFIX:?deps prefix}
cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PREFIX" -DSLIC3R_BUILD_TESTS=ON > e33/cfg.log 2>&1 || { echo "configure failed"; tail -50 e33/cfg.log; exit 1; }
cmake --build /build -j"$JOBS" --target slic3r-app-launcher slic3r-biz-algorithms-tests > e33/build.log 2>&1 || { echo "build failed"; tail -80 e33/build.log; exit 1; }
cd e33
mkdir -p out30
# Kernel reproducers (#278, #279), bounded
T=$(find /build -name slic3r-biz-algorithms-tests -type f | head -1)
python3 -B scripts/bounded.py unit_clipper_utils 900 24 out30/unit_clipper_utils.log -- \
  "$T" "[algorithms-clipper-utils]" --durations yes >> out30/runs.jsonl
L=$(ls /build/src/slic3r-app-launcher/slic3r-app-launcher)
bash scripts/run30.sh "$L"
cp -n models280/*.stl models/
CASES=scripts/cases280.txt bash scripts/run30.sh "$L"
rm -f out30/mmu_profiles.txt
CASES=scripts/cases_rerun.txt bash scripts/run30.sh "$L"
echo "==> build30 done"
