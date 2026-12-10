# End-to-end run of the launcher with the test post-processor bundle (#466).
B=$PWD/build-prusaslicer3-u26/src/slic3r-app-launcher/slic3r-app-launcher
SRC=$PWD
P=$PWD/src/slic3r-app-cli/test/data/post-processors
T=$(mktemp -d)
cd "$T"
python3 - cube.stl <<'PY'
import struct,sys
s=20.0
v=[(0,0,0),(s,0,0),(s,s,0),(0,s,0),(0,0,s),(s,0,s),(s,s,s),(0,s,s)]
f=[(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)]
with open(sys.argv[1],'wb') as o:
    o.write(b'\0'*80); o.write(struct.pack('<I',len(f)))
    for a,b,c in f:
        o.write(struct.pack('<3f',0,0,0))
        for i in (a,b,c): o.write(struct.pack('<3f',*v[i]))
        o.write(b'\0\0')
PY
run() { echo "\$ slic3r-app-launcher $*"; "$B" "$@" 2> err.txt; rc=$?; grep -v -e DBus -e 'Dbus' -e 'bed model' -e 'stl_open_count_facets' err.txt; echo "exit code: $rc"; echo; }

echo "== 1. Slicing with a print post-processor (ASCII) =="
run --export-gcode --plugin-dir "$P" --print-post-processors org.test.cli.marker -o job.gcode cube.stl
ls job.gcode && head -n 3 job.gcode && grep -n -m3 -e 'CLI_MARKER' job.gcode
echo

echo "== 2. Slicing to binary G-code with a post-processor and a rename =="
run --export-gcode --plugin-dir "$P" --binary-gcode --output-filename-format job.bgcode \
  --print-post-processors '{"plugin":"org.test.cli.marker","version":"1.0.0","enabled":true,"params":{"text":"BINARY_MARKER","rename":"renamed.bgcode"}}' \
  cube.stl
ls *.bgcode 2>/dev/null; for f in *.bgcode; do printf '%s magic: ' "$f"; head -c 4 "$f"; echo; done
echo

echo "== 3. plugin post-process on the binary result, written as ASCII =="
run plugin post-process --plugin-dir "$P" --plugin org.test.cli.marker --param text=SECOND -o post.gcode renamed.bgcode
ls post.gcode && head -n 2 post.gcode && grep -n -e 'BINARY_MARKER' -e 'SECOND' post.gcode | head
echo

echo "== 4. A failing post-processor: no output, exit code not 0 =="
run --export-gcode --plugin-dir "$P" --print-post-processors org.test.cli.failing -o failed.gcode cube.stl
ls failed.gcode 2>&1
echo

echo "== 5. A post-processor that warns =="
run --export-gcode --plugin-dir "$P" --print-post-processors '{"plugin":"org.test.cli.marker","version":"1.0.0","enabled":true,"params":{"warn":"demo warning"}}' -o warned.gcode cube.stl
echo

echo "== 6. A missing post-processor fails before slicing =="
run --export-gcode --plugin-dir "$P" --print-post-processors org.example.missing -o missing.gcode cube.stl
ls missing.gcode 2>&1
echo

echo "== 7. A 2.9.7 INI with a post_process script: no prompt, the script is not imported =="
sed 's#^post_process = $#post_process = /usr/local/bin/script.py#' "$SRC/src/slic3r-shared/test/data/legacy_2_9_7_mk4s_full.ini" > legacy.ini
grep -n '^post_process' legacy.ini
run --export-gcode --load legacy.ini -o legacy.gcode cube.stl
ls legacy.gcode && grep -c '^; post_process' legacy.gcode
cd / && rm -rf "$T"
