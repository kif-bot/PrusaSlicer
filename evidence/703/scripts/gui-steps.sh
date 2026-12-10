#!/usr/bin/env bash
# Opens the project, clicks Slice and waits for the result.
# Usage: gui-steps.sh <build dir> <project> <output dir>
click() { echo "POST /mouse {\"action\":\"move\",\"x\":$1,\"y\":$2}" ; echo "POST /mouse {\"action\":\"down\",\"x\":$1,\"y\":$2}"; echo "POST /mouse {\"action\":\"up\",\"x\":$1,\"y\":$2}"; }
mapfile -t STEPS < <(click 1454 933; echo "sleep 40"; echo "GET /status")
bash "$(dirname "$0")/gui.sh" "$1" "$2" "$3" "${STEPS[@]}"
