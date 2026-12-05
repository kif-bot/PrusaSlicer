#!/bin/bash
# Runs the command line reproducers of the third review round of epic #3.
# Usage: run-cli-r3.sh LAUNCHER OUTFILE   (run from the directory with this script, as an
# unprivileged user on Linux)
B=$1; OUT=$2
rm -rf work; mkdir -p work/out work/models
export HOME=$PWD/work/home; mkdir -p "$HOME"
python3 gen_cube.py work/models/cube20.stl
: > "$OUT"; OUT=$(realpath "$OUT")
cd work
P=(--datadir dd --loglevel 1 --printer-profile "Prusa MK4 0.4" --print-profile "0.20mm SPEED @MK4 0.4" --material-profile "Prusament PLA @MK4 0.4")
run() { # run TITLE ARGS...
  local t=$1; shift
  local shown="" a; for a in "$@"; do case "$a" in *" "*) shown+=" \"$a\"";; *) shown+=" $a";; esac; done
  { echo "# $t"; echo "\$ ${ENV_SHOWN}prusa-slicer$shown"; timeout 120 "$B" "$@" > raw.txt 2>&1; rc=$?
    # drop timestamped log lines, keep the program output
    sed 's/\x1b\[[0-9;]*m//g' raw.txt | grep -v -P '^\[20[^\]]*\] \[(info|warning|error)\] \[(?!Assert\.cpp)' \
      | sed 's/^\[20[0-9-]* [0-9:.]*\] //' | grep -v '^ *at \|^#[ 0-9]' | head -20
    if [ $rc = 124 ]; then echo "(did not finish within 120 s, killed)"
    elif [ $rc -ge 128 ]; then echo "(process killed by signal $((rc-128)))"; fi
    echo "exit code: $rc"; echo; } >> "$OUT"
}
note() { echo "\$ $1"; eval "$1" 2>&1 | sed 's/^ls: //'; echo; }
ENV_SHOWN=""
ln -sf /dev/full out/write-failure.obj
run "OBJ export into an output that fails on write (symbolic link to /dev/full)" "${P[@]}" --export-obj -o out/write-failure.obj models/cube20.stl
run "OBJ export (control)" "${P[@]}" --export-obj -o out/cube.obj models/cube20.stl
note "test -s out/cube.obj && echo written" >> "$OUT"
mkdir -p dd-cache/presets/user/unused; ln -s loop dd-cache/presets/user/unused/loop
run "preset cache generation with a symbolic link pointing to itself in an unused user preset folder" --datadir dd-cache --loglevel 1 --generate-preset-cache
note "ls dd-cache/cache/bundle_cache" >> "$OUT"
run "preset cache generation (control)" --datadir dd-cache2 --loglevel 1 --generate-preset-cache
note "ls dd-cache2/cache/bundle_cache" >> "$OUT"
ln -sf /dev/full out/config-write-failure.json
run "configuration save into an output that fails on write (symbolic link to /dev/full)" "${P[@]}" --save out/config-write-failure.json
run "configuration save (control)" "${P[@]}" --save out/config.json
note "test -s out/config.json && echo written" >> "$OUT"
mkdir -p tmp-readonly; chmod 555 tmp-readonly
ENV_SHOWN="TMPDIR=tmp-readonly "
TMPDIR=$PWD/tmp-readonly run "G-code export with a temporary folder that cannot be written" "${P[@]}" --export-gcode -o out/cube-tmp.gcode models/cube20.stl
ENV_SHOWN=""
note "ls out/cube-tmp.gcode" >> "$OUT"
chmod 755 tmp-readonly
run "plugin key generation with the public key written into /dev/full" plugin keygen -p /dev/full -P out/private.pem
run "plugin key generation (control)" plugin keygen -p out/public.pem -P out/private2.pem
ln -sf /dev/full out/write-failure.3mf
run "3MF export into an output that fails on write (symbolic link to /dev/full; checked, unchanged)" "${P[@]}" --export-3mf -o out/write-failure.3mf models/cube20.stl
run "successful slicing (control)" "${P[@]}" --export-gcode -o out/cube.gcode models/cube20.stl
cd ..; sed -i "s#$PWD/work/##g; s#$PWD/##g" "$OUT"
