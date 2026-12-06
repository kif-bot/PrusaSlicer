# Helpers for the E05 GUI evidence. Sourced from the workdir root, inside the build env.
set -u
BUILD=${BUILD:-build-prusaslicer3-u26}
AUTH="Authorization: Basic $(printf 'test:pw' | base64)"
URL=http://127.0.0.1:18080
export HOME=/tmp/e5-home   # throwaway profile; neutral path, it shows in the Preferences
export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
DATADIR=$HOME/data
SETTINGS="$DATADIR/shared_runtime/PrusaSlicer.json"

start_x() {
  Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
  sleep 1; openbox & sleep 1
}
stop_x() { kill $XPID 2>/dev/null; sleep 1; }

start_app() {
  dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --datadir "$DATADIR" --test 18080:pw >> "$OUT/app.log" 2>&1 & APID=$!
  for i in $(seq 1 120); do
    if curl -sf -H "$AUTH" $URL/status | grep -q '"ready":true'; then sleep 3; return 0; fi
    sleep 1
  done
  echo "app not ready"; return 1
}
# Ends the app without a normal close, as a crash or a forced quit does.
kill_app() { pkill -KILL -P $APID 2>/dev/null; kill -KILL $APID 2>/dev/null; wait $APID 2>/dev/null; sleep 1; }
tree() { curl -sf -H "$AUTH" $URL/tree; }
dialogs() { curl -sf -H "$AUTH" $URL/dialogs; }
shot() { import -window root "$OUT/$1.png"; }
mouse() { curl -sf -H "$AUTH" -X POST $URL/mouse -d "{\"action\":\"$1\",\"x\":$2,\"y\":$3}" >/dev/null; }
click() { mouse move $1 $2; mouse down $1 $2; mouse up $1 $2; sleep 1; }
key() { curl -sf -H "$AUTH" -X POST $URL/key -d "{\"key\":\"$1\"}" >/dev/null; sleep 1; }
open_services() { click 40 17; sleep 1; click 60 135; sleep 2; click 460 233; sleep 2; }
close_prefs() { click 1085 153; sleep 1; }   # the X of the Preferences dialog
# Ends the app normally through Menu > Exit.
exit_app() { click 40 17; sleep 1; click 60 220; for i in $(seq 1 30); do kill -0 $APID 2>/dev/null || break; sleep 1; done; kill_app; }
settings_summary() {
  python3 - "$SETTINGS" <<'PY'
import json,sys
try:
    j=json.load(open(sys.argv[1]))
    s=j.get("app_config_settings",{})
    print({k:s.get(k) for k in ("initialized","enable_prusa_account","enable_printables","theme")})
except Exception as e:
    print("settings file unreadable:", type(e).__name__)
PY
}
fresh_profile() { rm -rf "$HOME"; mkdir -p "$(dirname "$SETTINGS")"; cp evidence-5/seed.json "$SETTINGS"; }
