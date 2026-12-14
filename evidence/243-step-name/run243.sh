# usage: bash .ihjobs/run243.sh <tag base|head> ; writes ev243/<tag>/
set -u
TAG=$1; B=build; O=ev243/$TAG; rm -rf "$O"; mkdir -p "$O"
cmake --build $B -j8 --target slic3r-shared-tests slic3r-app-launcher > "$O/build.log" 2>&1; echo "build=$?" > "$O/status.txt"
T=$B/src/slic3r-shared/slic3r-shared-tests
L=$B/src/slic3r-app-launcher/slic3r-app-launcher
# New test only.
( "$T" "A STEP object is named after the file name without its suffix" ) > "$O/test_new.log" 2>&1
rc=$?; echo "test_new exit=$rc" >> "$O/status.txt"; [ $rc -gt 128 ] && echo "test_new signal=$((rc-128)) ($(kill -l $((rc-128))))" >> "$O/status.txt"
# All STEP tests.
( "$T" "[step]" ) > "$O/test_step_tag.log" 2>&1; echo "test_step_tag exit=$?" >> "$O/status.txt"
# CLI load check.
test -e $B/src/slic3r-app-launcher/OCCTWrapper.so || ln -s ../OCCTWrapper.so $B/src/slic3r-app-launcher/OCCTWrapper.so
D=/tmp/ev243-cli; rm -rf "$D"; mkdir -p "$D"
for n in "box 10.0 mm.step" "part.v2.stp" ".hidden.step"; do
  cp src/slic3r-shared/test/data/test_step/test.step "$D/$n"
  echo "### slic3r-app-launcher --info '$n'" >> "$O/cli_info.log"
  ( cd "$D" && "$L" --info "$n" ) >> "$O/cli_info.log" 2>&1; rc=$?
  echo "### exit=$rc" >> "$O/cli_info.log"; echo "cli '$n' exit=$rc" >> "$O/status.txt"
done
echo done > "$O/done"
