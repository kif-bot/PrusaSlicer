#!/usr/bin/env bash
# Usage: job.sh <build dir> <out dir> <legacy fixture dir> [before]
# The scenarios, each with a new throwaway profile (HOME and XDG_CONFIG_HOME):
#   legacy:   a fake PrusaSlicer 2.x data directory (a copy of the fixture) under
#             $XDG_CONFIG_HOME/PrusaSlicer; the welcome dialog, a click on the import button, the
#             welcome dialog finished, then the import.
#   dismiss:  the same profile type; "Don't show again", then the application started again.
#   none:     no 2.x data directory.
# With "before", only the legacy scenario's welcome dialog is recorded.
BUILD=$(cd "$1" && pwd); OUT=$2; FIXTURE=$(cd "$3" && pwd); MODE=${4:-}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
P=$OUT/profiles; rm -rf "$P"
fake() { mkdir -p "$1/.config"; cp -r "$FIXTURE" "$1/.config/PrusaSlicer"; }
fake "$P/legacy"
if [ "$MODE" = before ]; then
    "$HERE/run.sh" "$BUILD" "$P/legacy" "$OUT/before" welcome.py before
    exit $?
fi
"$HERE/run.sh" "$BUILD" "$P/legacy" "$OUT/legacy" welcome.py legacy import "$P/legacy/.config/PrusaSlicer"
fake "$P/dismiss"
"$HERE/run.sh" "$BUILD" "$P/dismiss" "$OUT/dismiss" welcome.py dismiss dismiss
"$HERE/run.sh" "$BUILD" "$P/dismiss" "$OUT/dismiss" welcome.py restart
mkdir -p "$P/none"
"$HERE/run.sh" "$BUILD" "$P/none" "$OUT/none" welcome.py none
find "$P" -name 'PrusaSlicer.json' -path '*shared_runtime*' | while read -r f; do
    echo "$(basename "$(dirname "$(dirname "$(dirname "$f")")")") $(grep -o '"legacy_preset_import_offer_dismissed"[^,}]*' "$f")"
done > "$OUT/dismissed-flags.txt"
