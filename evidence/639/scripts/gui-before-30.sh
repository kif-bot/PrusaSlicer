source evidence-639/lib.sh
for i in $(seq 1 120); do get /status | grep -q '"ready":true' && break; sleep 1; done
sleep 3
click 1363 120; sleep 2
mouse move 1030 236; sleep 1
mouse move 1144 236; click 1144 236
snap b-open
