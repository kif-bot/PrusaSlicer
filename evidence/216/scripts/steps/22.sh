source evidence-216/lib.sh
click 1159 578; sleep 3                                  # Save
python3 -B evidence-216/sheetof.py "$DATA"
click 1363 120; sleep 3
mouse move 900 236; sleep 1; mouse move 1144 236; sleep 1
click 1144 236
snap 7-settings-reopened-again 3
get /dialogs; echo
touch "${CMDDIR:-evidence-216/cmd}/STOP"
