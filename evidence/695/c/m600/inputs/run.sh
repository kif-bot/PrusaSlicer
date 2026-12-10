#!/bin/sh
# usage: sh run.sh <slic3r-app-launcher> <out-dir>   (run in a directory with the inputs of ../README.md and these)
L=$1; O=$2; mkdir -p "$O"
run() { name=$1; shift; "$L" "$@" > "$O/$name.log" 2>&1; echo "RC=$?" >> "$O/$name.log"; }
run ini-14584 --export-gcode --output "$O/ini-14584.gcode" --load config-14584.ini cube.stl
run ini-14584-m600 --export-gcode --output "$O/ini-14584-m600.gcode" --load config-14584.ini --load m600.ini cube.stl
run ini-14584-matrix --export-gcode --output "$O/ini-14584-matrix.gcode" --load config-14584.ini --load infill-2.ini --load matrix.ini cube.stl
run dragon-14339 --loglevel 3 --export-gcode --output "$O/dragon-14339.gcode" dragon-14339.3mf
