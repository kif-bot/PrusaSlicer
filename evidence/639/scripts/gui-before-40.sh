source evidence-639/lib.sh
for i in $(seq 1 120); do get /status | grep -q '"ready":true' && break; sleep 1; done
sleep 3
click 1363 120
snap before-4-restarted-list
grep -o '"physical_printer_user_given_name": *"[^"]*"' evidence-639/data-before/physical_printer/*.json | sed 's#.*/##'
touch evidence-639/cmd/STOP
