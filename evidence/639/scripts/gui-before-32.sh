source evidence-639/lib.sh
D=evidence-639/data-before/physical_printer
chmod 0400 $D/*.json; ls -l $D | awk 'NR>1{print $1, $NF}'
click 1160 578
snap before-2-save-pressed 3
get /dialogs > evidence-639/dialogs-before.json; cat evidence-639/dialogs-before.json; echo
grep -n "physical\|Physical" evidence-639/cmd/app.log | tail -3 | sed "s#$PWD#.#g"
click 1363 120
snap before-3-list
touch evidence-639/cmd/STOP
