#!/bin/bash
# #971: slice the cube twice with master and once with the prototype, keep the G-codes and diff them.
cd /cache/src; export HOME=/cache/src/e971/out/home
B=/cache/build/src/slic3r-app-launcher/slic3r-app-launcher
A=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4" tests/data/20mm_cube.obj)
mkdir -p /cache/d; for v in master master2 proto; do b=$B.${v%2}; $b -g -o /cache/d/$v.gcode "${A[@]}" >/dev/null 2>&1; done
diff /cache/d/master.gcode /cache/d/master2.gcode | head -8; echo ===; diff /cache/d/master.gcode /cache/d/proto.gcode | head -8
