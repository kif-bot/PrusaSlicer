#!/bin/bash
# Runs the command line cases of #450 and prints a transcript. Run from the workdir root inside the
# build environment: bash evidence-450/cli.sh <build-dir> <work-dir>
BIN=$PWD/$1/src/slic3r-app-launcher/slic3r-app-launcher
HERE=$PWD/evidence-450
WORK=$2
mkdir "$WORK" || { echo "$WORK must be a new directory"; exit 1; }
mkdir "$WORK/out" && cd "$WORK"
python3 "$HERE/make_cube.py" cube.stl
python3 "$HERE/make_cube.py" cubes.stl 30
FFF=(--printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
run() {
    local env=$1; shift
    local shown=() a
    for a in "$@"; do [[ "$a" =~ [[:space:]@] ]] && shown+=("'$a'") || shown+=("$a"); done
    echo "\$ $env prusa-slicer ${shown[*]}"
    env $env "$BIN" --loglevel 0 "$@" 2>&1 | grep -v '^\[20' | sed "s|$PWD/||g" | grep -v '^\s*$' | head -8
    echo "exit code: ${PIPESTATUS[0]}"; echo
}
# Item 2: the system temporary folder (TMPDIR) is not a folder.
echo "not a folder" > not_a_folder
run TMPDIR=not_a_folder "${FFF[@]}" --export-gcode -o out/cube.gcode cube.stl
# Item 4: the disk gets full while the 3MF model is written. The limit of the size of written files
# makes the write fail with EFBIG (the signal it would send is ignored, as a full disk sends none).
LIMIT=(python3 -c 'import os, resource, signal, sys; signal.signal(signal.SIGXFSZ, signal.SIG_IGN); resource.setrlimit(resource.RLIMIT_FSIZE, (2048, 2048)); os.execv(sys.argv[1], sys.argv[1:])')
echo "\$ (file size limit 2 KiB) prusa-slicer --export-3mf -o out/cubes.3mf cubes.stl"
"${LIMIT[@]}" "$BIN" --loglevel 0 --export-3mf -o out/cubes.3mf cubes.stl 2>&1 | grep -v '^\[20' | sed "s|$PWD/||g" | grep -v '^\s*$' | head -8
echo "exit code: ${PIPESTATUS[0]}"
