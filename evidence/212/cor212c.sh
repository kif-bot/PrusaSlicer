#!/bin/bash
# #212 corpus addition: the issue project without arcs, with and without the cooling slowdown.
W=$PWD; B3=$W/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
cd e23; O=$1; mkdir -p $O; export HOME=$W/e23/$O/home; mkdir -p $HOME
s() { n=$1; shift; timeout 900 $B3 "$@" -g --output $O/$n.gcode > $O/$n.log 2>&1; echo "$n rc=$?"; }
s i212-noarc --arc-fitting disabled in/i212.3mf
s i212-noarc-nocool --arc-fitting disabled --no-cooling in/i212.3mf
echo COR_DONE
