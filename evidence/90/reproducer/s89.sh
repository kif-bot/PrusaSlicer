# #89: services enabled in Preferences are forgotten when the app does not close normally.
source evidence-5/lib.sh
OUT=evidence-5/$1; rm -rf "$OUT"; mkdir -p "$OUT"
fresh_profile; start_x
{
echo "1. Profile as after a first run that disabled the services:"; settings_summary
start_app
open_services; shot 1-services-before-change
click 761 540; sleep 1; click 761 585; sleep 2
dialogs > "$OUT/dialogs-after-toggle.json"
shot 2-services-enabled
close_prefs; sleep 3
echo "2. Printables and Prusa Account enabled in Preferences, 3 s later the app ends without a normal close (crash, forced quit):"; settings_summary
kill_app
echo "3. Settings file after the app ended:"; settings_summary
start_app
open_services; shot 3-services-after-restart
echo "4. After the restart:"; settings_summary
kill_app
} > "$OUT/transcript.txt" 2>&1
stop_x
