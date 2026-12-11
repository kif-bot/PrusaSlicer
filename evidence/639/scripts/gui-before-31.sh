source evidence-639/lib.sh
D=evidence-639/data-before/physical_printer
click 1163 107; sleep 2
click 762 404; selectall; text "Office printer"
sleep 2; shot before-1-edited
get /tree > evidence-639/tree.json
