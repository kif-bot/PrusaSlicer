#!/usr/bin/env bash
# Measures the time from the application launch until its test server reports ready:true, with
# many installed fonts. Runs the application RUNS times with the same profile, so the second and
# later runs can use the font list cache of the first one.
# Usage: startup-time.sh <build dir> <out dir> <fonts dir> <runs>
set -u
BUILD=$1; OUT=$2; FONTS=$3; RUNS=$4
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd); FONTS=$(cd "$FONTS" && pwd)
export HOME=$OUT/home; rm -rf "$HOME"; mkdir -p "$HOME"
cat > "$OUT/fonts.conf" <<CONF
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig>
  <include ignore_missing="yes">/etc/fonts/fonts.conf</include>
  <dir>$FONTS</dir>
  <cachedir>$OUT/fc-cache</cachedir>
</fontconfig>
CONF
export FONTCONFIG_FILE=$OUT/fonts.conf
fc-cache -f > /dev/null 2>&1
echo "font families: $(fc-list : family | sort -u | wc -l)" | tee "$OUT/result.txt"
export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :99 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & OPID=$!; sleep 1
AUTH=$(printf 'test:pw' | base64)
for run in $(seq 1 "$RUNS"); do
    start=$(date +%s.%N)
    setsid dbus-run-session -- "$BUILD/src/slic3r-app-launcher/slic3r-app-launcher" --test 18080:pw > "$OUT/app-$run.log" 2>&1 & APID=$!
    ready=""
    for i in $(seq 1 1800); do
        if curl -sf -H "Authorization: Basic $AUTH" http://127.0.0.1:18080/status 2>/dev/null | grep -q '"ready":true'; then
            ready=$(date +%s.%N); break
        fi
        sleep 0.1
    done
    if [ -n "$ready" ]; then
        echo "run $run: ready after $(awk "BEGIN{printf \"%.1f\", $ready - $start}") s" | tee -a "$OUT/result.txt"
    else
        echo "run $run: not ready after 180 s" | tee -a "$OUT/result.txt"
    fi
    import -window root "$OUT/screen-$run.png"
    # The application runs in its own process group, stop all of it.
    kill -- -$APID; wait $APID 2>/dev/null
    for i in $(seq 1 100); do
        curl -s -o /dev/null http://127.0.0.1:18080/status || break
        sleep 0.2
    done
done
kill $OPID $XPID
