#!/bin/bash
# Runs the E01 command line cases; usage: cli.sh BUILD_DIR
cd "$(dirname "$0")"
mkdir -p bin && ln -sf "$(cd .. && pwd)/$1/src/slic3r-app-launcher/slic3r-app-launcher" bin/prusa-slicer
export PATH="$PWD/bin:$PATH"
run() {
    echo "\$ prusa-slicer $*"
    out=$(prusa-slicer "$@" 2>&1); status=$?
    printf '%s\n' "$out" | grep -v '^\s*$' | head -${HEADN:-6}
    [ "$(printf '%s\n' "$out" | grep -vc '^\s*$')" -gt "${HEADN:-6}" ] && echo "[...]"
    echo "exit status: $status"; echo
}
run --support-material off
run --support-material none --help-fff
run --tower-speed layer1,fastest --help-fff
run --seam-gap-distance wide
run --seam-gap-distance 40%% --help-fff
run --scarf-seam-start-height half
run --scale big
run plugin keygen -k large
