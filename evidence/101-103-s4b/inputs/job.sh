#!/bin/bash
# job.sh <build> <out>: the menu, Import Config of an INI, Import Config from Project of a 3MF made of
# the same INI, and Import Config of an INI with an unknown printer model.
set -x
E=$(cd "$(dirname "$0")" && pwd)
D=/tmp/legacy-config; rm -rf $D; mkdir -p $D
INI=src/slic3r-shared/test/data/legacy_2_9_7_mk4s_e2e.ini
cp $INI $D/legacy_2_9_7_mk4s_e2e.ini
sed 's/^printer_model = MK4S$/printer_model = NO_SUCH_PRINTER/' $INI > $D/legacy_unknown_model.ini
python3 "$E/make3mf.py" $INI $D/legacy_2_9_7_mk4s_e2e.3mf
rm -rf "$2"; mkdir -p "$2"
"$E/run.sh" "$1" "$2/menu" menu.py; r0=$?
"$E/run.sh" "$1" "$2/config" config.py "Import Config..." $D/legacy_2_9_7_mk4s_e2e.ini; r1=$?
"$E/run.sh" "$1" "$2/project" config.py "Import Config from Project..." $D/legacy_2_9_7_mk4s_e2e.3mf; r2=$?
"$E/run.sh" "$1" "$2/error" config.py "Import Config..." $D/legacy_unknown_model.ini error; r3=$?
echo "r0=$r0 r1=$r1 r2=$r2 r3=$r3"
[ $r0 = 0 ] && [ $r1 = 0 ] && [ $r2 = 0 ] && [ $r3 = 0 ]
