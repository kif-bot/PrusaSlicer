# Open e778/ex/labels.3mf in the desktop app headless and take screenshots of the object list.
set -u
OUT=e778/gui; rm -rf $OUT; mkdir -p $OUT
export HOME=$PWD/$OUT/home; mkdir -p "$HOME"
export DISPLAY=:98 LIBGL_ALWAYS_SOFTWARE=1
Xvfb :98 -screen 0 1600x1000x24 -nolisten tcp & XPID=$!
sleep 1; openbox & sleep 1
dbus-run-session -- build-u26/src/slic3r-app-launcher/slic3r-app-launcher --test 18081:pw e778/ex/labels.3mf > $OUT/app.log 2>&1 & APID=$!
AUTH=$(printf 'test:pw' | base64); H=(-H "Authorization: Basic $AUTH")
for i in $(seq 1 120); do curl -sf "${H[@]}" http://127.0.0.1:18081/status > $OUT/status.json && grep -q '"ready":true' $OUT/status.json && break; sleep 1; done
cat $OUT/status.json; echo
sleep 5
curl -sf "${H[@]}" http://127.0.0.1:18081/dialogs > $OUT/dialogs1.json; echo "dialogs1: $(head -c 600 $OUT/dialogs1.json)"
import -window root $OUT/screen1.png
curl -sf "${H[@]}" http://127.0.0.1:18081/tree > $OUT/tree1.json; echo "tree1 bytes $(wc -c < $OUT/tree1.json)"
kill $APID; sleep 2; kill $XPID
