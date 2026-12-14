#!/bin/bash
# #952 follow-up: place the SIGSEGV of the L_split_1 slice run (painting string "1": a split code
# with no children). The job image has no debugger, so a small LD_PRELOAD handler
# (scripts/segv/segv_bt.c) prints the raw backtrace at the fault, and addr2line resolves it to
# function names (directory parts stripped). Bounded to 300 s.
set -u
O=e33/out952g; mkdir -p "$O"
B=/build; L=$B/src/slic3r-app-launcher/slic3r-app-launcher
sha256sum "$L" | cut -c1-64 > "$O/launcher.sha256"
{ for t in gdb lldb valgrind eu-stack addr2line cc; do printf '%s: ' $t; command -v $t >/dev/null && echo yes || echo no; done; } > "$O/tools.txt"
cc -O1 -g -shared -fPIC -o "$O/segv_bt.so" e33/scripts/segv/segv_bt.c > "$O/cc.log" 2>&1 || { echo "cc failed"; cat "$O/cc.log"; exit 1; }
HOME=$PWD/$O/home; mkdir -p "$HOME"; export HOME
SO=$PWD/$O/segv_bt.so
cd e33
P=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
LD_PRELOAD=$SO python3 -B scripts/bounded.py L_split_1.slice 300 8 out952g/run.log -- "$L" "${P[@]}" --dont-arrange -g --no-binary-gcode -o out952g/L_split_1.gcode models952/L_split_1.3mf > out952g/runs.jsonl
rm -f out952g/L_split_1.gcode
sed -n '/== segv_bt: fault backtrace ==/,$p' out952g/run.log | grep -E '\(\+?0x|\[0x' > out952g/raw_frames.txt
# resolve frames of the launcher itself: "path(+0xOFF) [0xADDR]" or "path(sym+0xOFF) [0xADDR]"
: > out952g/backtrace.txt
while read -r line; do
  mod=${line%%(*}; mod=${mod##*/}
  off=$(echo "$line" | sed -nE 's/.*\(\+(0x[0-9a-f]+)\).*/\1/p')
  if [ "$mod" = slic3r-app-launcher ] && [ -n "$off" ]; then
    echo "$mod $(addr2line -f -C -i -e "$L" "$off" | sed -E 's|/[^ :]*/||g' | paste -sd' ' -)" >> out952g/backtrace.txt
  else
    echo "$line" | sed -E 's|/[^ (]*/||g; s/ \[0x[0-9a-f]+\]//' >> out952g/backtrace.txt
  fi
done < out952g/raw_frames.txt
echo "==> job_952g done"
