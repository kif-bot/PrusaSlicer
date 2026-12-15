#!/bin/bash
# Print time per virtual model, master against fix: the slicer estimate of the G-code header (with physical paint of
# tool 2 as the reference) and the time of the walls at the programmed feedrate (gpaths.py times, wall types only;
# its infill split by type is not reliable on the INDX, whose tool change sequence the parser does not follow).
# Usage: timetable.sh <master g dir> <fix g dir>
set -u
M=$1; F=$2; HERE=$(dirname "$0")
est() { grep -m1 'estimated printing time (normal mode)' "$1" | sed 's/.*= //'; }
echo "| model | slicer estimate master | fix | physical tool 2 (fix) | wall time master → fix |"
echo "|---|---|---|---|---|"
for m in xl-side indx-side xl-both indx-both xl-mod indx-mod xl-top indx-top; do
  a=$M/proj-$m-ve.gcode; b=$F/proj-$m-ve.gcode; p=$F/proj-$m-2.gcode
  w=$(python3 -B "$HERE/gpaths.py" times "$a" "$b" | grep -E 'External perimeter|: master' | grep -E 'Perimeter|perimeter' \
      | sed -E 's/^(T[0-9]+) ([A-Za-z ]+): master ([0-9]+) s, fix ([0-9]+) s, (.*)$/\1 \2 \3→\4 s (\5)/' | paste -sd ';' | sed 's/;/; /g')
  echo "| $m-ve | $(est "$a") | $(est "$b") | $(est "$p") | $w |"
done
