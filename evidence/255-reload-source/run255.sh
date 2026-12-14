# usage: bash .ihjobs/run255.sh <tag base|head> ; writes ev255/<tag>/
set -u
TAG=$1; B=build; O=ev255/$TAG; rm -rf "$O"; mkdir -p "$O"
cmake --build $B -j8 --target slic3r-shared-tests > "$O/build.log" 2>&1; echo "build=$?" > "$O/status.txt"
T=$B/src/slic3r-shared/slic3r-shared-tests
run() { # name, log, args...
  local log=$1; shift
  ( "$T" "$@" ) > "$O/$log" 2>&1; local rc=$?
  echo "$log exit=$rc" >> "$O/status.txt"
}
run test_tag.log "[VolumeReloadLogic]"
run test_reload_twice.log "A volume reloaded from a 3MF can be reloaded again"
run test_import_raw_3mf.log "A volume imported from a 3MF without configuration can be reloaded from disk"
P="The volume sources stored in a project 3MF are kept"
run test_project_opened.log "$P" -c "opened as a project"
run test_project_import_sourced.log "$P" -c "imported as geometry, a volume with a stored source keeps it"
run test_project_import_unsourced.log "$P" -c "imported as geometry, a volume without a stored source comes from the project"
run test_config_less_project.log "A volume of a 3MF without configuration opened as a project can be reloaded from disk"
run test_reload_project_keeps_3mf.log "A volume reloaded from a project 3MF keeps the project as its source"
run test_zero_volume_duplicate_names.log "A 3MF with an object of zero volume reloads the right object"
echo done > "$O/done"
