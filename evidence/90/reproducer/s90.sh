# #90: a settings file cut short by an interrupted in-place write.
source evidence-5/lib.sh
OUT=evidence-5/$1; rm -rf "$OUT"; mkdir -p "$OUT"
fresh_profile; start_x
{
start_app
open_services; click 761 540; sleep 1; close_prefs
click 40 17; sleep 1; click 60 135; sleep 2; click 460 196; sleep 2; shot 0-general-before   # General page
close_prefs
exit_app
echo "1. Settings saved by a normal exit (Printables enabled):"; settings_summary
SIZE=$(stat -c %s "$SETTINGS"); head -c $((SIZE/2)) "$SETTINGS" > "$SETTINGS.cut"; mv "$SETTINGS.cut" "$SETTINGS"
echo "2. The settings file is cut to half its size, as an interrupted in-place write leaves it:"; settings_summary
ls "$(dirname "$SETTINGS")" | sed 's/[0-9]\{8\}-[0-9]\{6\}/<time>/'
start_app
dialogs > "$OUT/dialogs-at-start.json"
shot 1-after-restart
open_services; shot 2-services-after-restart
echo "3. After the restart:"; settings_summary
ls "$(dirname "$SETTINGS")" | sed 's/[0-9]\{8\}-[0-9]\{6\}/<time>/'
kill_app
} > "$OUT/transcript.txt" 2>&1
stop_x
