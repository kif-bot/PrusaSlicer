F=(--gcode-flavor marlin2 --skirts 0 --fill-density 10%)
bash e778/ex2.sh e778/ex/labels.3mf items-fw "${F[@]}" --gcode-label-objects firmware
bash e778/ex2.sh e778/ex/labels.3mf items-op "${F[@]}" --gcode-label-objects octoprint
bash e778/ex2.sh e778/ex/single.3mf dup-fw "${F[@]}" --gcode-label-objects firmware --duplicate 2
bash e778/ex2.sh e778/ex/single.3mf dup-op "${F[@]}" --gcode-label-objects octoprint --duplicate 2
