#!/bin/bash
# #279 profiling job (no committed code change): where does slicing of the dense touching grids spend
# its time? Base = the synced tree (master + the #278 fix). The build container has neither perf nor
# gdb, so the job applies e33/instr279.patch (thread-CPU counters and call stacks in the bundled
# Clipper), builds the launcher, slices each case of scripts/cases279p.txt bounded in time and
# address space, summarizes each profile with resolve279.py, and reverts the patch at the end.
# Run from the workdir root; JOBS=8.
set -u
O=${OUT279P:-e33/out279p}; mkdir -p "$O"
B=/build; L=$B/src/slic3r-app-launcher/slic3r-app-launcher
free -g > "$O/mem_start.txt"; nproc > "$O/nproc.txt"
{ command -v perf; command -v gdb; command -v nm; } > "$O/tools.txt" 2>&1
grep -c 'out.size() < 3' src/slic3r-biz-algorithms/src/Slic3r/Biz/Algorithms/ClipperUtils.cpp > "$O/fix278_present.txt" 2>&1
sha256sum bundled_deps/clipper/src/clipper.cpp > "$O/clipper_base.sha256"
grep -E '^CMAKE_BUILD_TYPE|^CMAKE_CXX_FLAGS_RELEASE:' $B/CMakeCache.txt > "$O/build_type.txt" 2>&1
patch -p1 --forward < e33/instr279.patch > "$O/instr_apply.log" 2>&1 || { echo "instrumentation patch failed"; cat "$O/instr_apply.log"; exit 1; }
revert() { patch -R -p1 < e33/instr279.patch > "$O/instr_revert.log" 2>&1; sha256sum bundled_deps/clipper/src/clipper.cpp > "$O/clipper_after_revert.sha256"; }
trap revert EXIT
cmake --build $B --target slic3r-app-launcher -j"${JOBS:-8}" > "$O/build.log" 2>&1 || { echo "build failed"; tail -30 "$O/build.log"; exit 1; }
sha256sum "$L" > "$O/launcher.sha256"
mkdir -p "$O/nm"; nm -C -n "$L" > "$O/nm/slic3r-app-launcher.txt" 2> "$O/nm.err"
grep -c 'prof279' "$O/nm/slic3r-app-launcher.txt" > "$O/instrumented_symbols.txt"

# The launcher as seen by the case loop: the profile file is named after the -o argument.
W=$PWD/$O/profiled-launcher.sh
cat > "$W" <<EOF
#!/bin/bash
out=""; prev=""
for a in "\$@"; do [ "\$prev" = "-o" ] && out="\$a"; prev="\$a"; done
[ -n "\$out" ] && export CLIPPER_PROF_OUT="\$PWD/\$out.prof"
exec "$L" "\$@"
EOF
chmod +x "$W"

HOME=$PWD/$O/home; mkdir -p "$HOME"; export HOME
MK3S=(--printer-profile "Prusa MK3S & MK3S+ 0.4" --print-profile "0.20mm QUALITY @MK3 0.4" --material-profile "Generic PLA@MK2.5_MK3 0.4")
COMMON=(--arc-fitting disabled --no-binary-gcode)
cd e33
OO=${O#e33/}
HAVE_CORPUS=0; [ -d corpus278 ] && HAVE_CORPUS=1; echo "corpus278 present: $HAVE_CORPUS" | tee "$OO/corpus.txt"
grep -v '^#' scripts/cases279p.txt | grep -v '^\s*$' | while IFS='|' read -r name model set tmo extra; do
  case "$name" in c-*) [ $HAVE_CORPUS = 1 ] || continue;; f-*) [ $HAVE_CORPUS = 0 ] || continue;; esac
  [ -n "${ONLY:-}" ] && [[ " $ONLY " != *" $name "* ]] && continue
  C=(--center 125,105); [[ "$extra" == *--center* ]] && C=()
  o=$OO/$name.gcode; rm -f "$o" "$o.prof" "$o.prof.z"
  run() { local m=$1; shift # shellcheck disable=SC2086
    python3 -B scripts/bounded.py "$name" "$tmo" "${AS_GB:-24}" "$o.log" -- "$W" "$@" "${COMMON[@]}" $extra -g -o "$o" "$m" >> "$OO/runs.jsonl" < /dev/null; }
  case "$set" in
    OWN) run "$model"; p=own
         if [ ! -s "$o" ]; then mv "$o.log" "$o.own.log"; run "${model%.3mf}-pm.3mf"; p=pm; fi
         if [ ! -s "$o" ]; then mv "$o.log" "$o.pm.log"; run "$model" "${MK3S[@]}" "${C[@]}"; p=mk3s-geometry; fi;;
    MK3S) run "$model" "${MK3S[@]}" "${C[@]}"; p=mk3s;;
  esac
  [ -s "$o" ] || p="$p FAILED"
  layers=$(grep -c '^;Z:' "$o" 2> /dev/null)
  wall=$(tail -1 "$OO/runs.jsonl" | python3 -B -c 'import json,sys; d=json.loads(sys.stdin.read()); print(d.get("elapsed_s", d.get("elapsed", "")))' 2> /dev/null)
  echo "$name: $p, $layers layers, $(tail -1 "$OO/runs.jsonl")"
  for f in "$o.prof" "$o.prof.z"; do
    [ -f "$f" ] || continue
    sfx=""; [ "$f" = "$o.prof.z" ] && sfx=".z"
    python3 -B scripts/resolve279.py "$name$sfx" "$f" "$OO/nm" $wall > "$OO/$name$sfx.summary.json"
    cp "$f" "$OO/$name$sfx.prof.txt"
    python3 -B -c 'import json,sys; d=json.load(open(sys.argv[1])); print("  ", {k: v for k, v in d.items() if k not in ("callers_pct_of_cpu", "steps_pct_of_cpu", "label")}); print("   callers", d["callers_pct_of_cpu"][:5])' "$OO/$name$sfx.summary.json"
  done
  [ -f "$o.prof" ] || echo "  no profile written"
  rm -f "$o" "$o.prof" "$o.prof.z"
done
cd ..
free -g > "$O/mem_end.txt"
echo "==> job_279p done"
