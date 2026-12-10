#!/bin/sh
# usage: sh run.sh <slic3r-app-launcher> <out-dir>   (run in the directory with the inputs)
L=$1; O=$2; mkdir -p "$O"
run() { name=$1; shift; "$L" "$@" > "$O/$name.log" 2>&1; echo "RC=$?" >> "$O/$name.log"; }
run bridges --export-gcode --output "$O/bridges.gcode" Bridges_fail.3mf
run ini-14584 --export-gcode --output "$O/ini-14584.gcode" --load config-14584.ini cube.stl
run ini-14584-infill-2 --export-gcode --output "$O/ini-14584-infill-2.gcode" --load config-14584.ini --load infill-2.ini cube.stl
run dragon-14339 --loglevel 3 --export-gcode --output "$O/dragon-14339.gcode" dragon-14339.3mf
