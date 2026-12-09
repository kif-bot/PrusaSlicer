#!/bin/bash
# job-hint.sh <build> <out>: a copy of the fixture whose physical printer keeps its password in the
# password store of the system (PrusaSlicer 2.9 writes "stored" in place of the password then).
E=$(cd "$(dirname "$0")" && pwd)
D=/tmp/legacy-2.9-stored
rm -rf $D && cp -r src/slic3r-shared/test/data/legacy_2_9_7_datadir $D
sed -i -e 's/^printhost_password =.*/printhost_password = stored/' -e 's/^printhost_authorization_type =.*/printhost_authorization_type = user/' -e 's/^printhost_user =.*/printhost_user = maker/' "$D/physical_printer/My MK3S Link.ini"
grep printhost "$D/physical_printer/My MK3S Link.ini"
rm -rf "$2"; mkdir -p "$2/hint"
"$E/run.sh" "$1" "$2/hint" hint.py
