#!/bin/bash
# Usage: cli.sh <launcher executable> <new output dir>
# Exports a project with the command line (--export-3mf) over an existing project file, in cases
# where the save fails, and records the exit code, the messages and whether the previous file is
# intact. Paths are replaced by <dir> in the transcript.
set -u
die() { echo "cli.sh: $*" >&2; exit 1; }
[ $# -eq 2 ] || die "usage: cli.sh <launcher executable> <new output dir>"
L=$(readlink -f "$1"); [ -x "$L" ] || die "$1 is not an executable"
[ -e "$2" ] && die "$2 exists, give a new directory"
mkdir -p "$2" && OUT=$(cd "$2" && pwd) || die "cannot create $2"
W=$(mktemp -d) || die "no scratch directory"
trap 'chmod -R u+w "$W" 2>/dev/null; rm -rf "$W"' EXIT
cd "$W" && mkdir profile && export HOME=$W/profile XDG_CONFIG_HOME=$W/profile XDG_CACHE_HOME=$W/profile
unset SLIC3R_LOGLEVEL

tetra() { printf 'solid c\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 20 0 0\nvertex 0 20 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 20 0\nvertex 0 0 20\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 0 20\nvertex 20 0 0\nendloop\nendfacet\nfacet normal 0 0 0\nouter loop\nvertex 20 0 0\nvertex 0 0 20\nvertex 0 20 0\nendloop\nendfacet\nendsolid c\n'; }
# A closed mesh of a few thousand facets (a tessellated box), so that its project does not fit
# below a small file size limit.
grid_box() { python3 - <<'PY'
n = 40
out = ["solid box"]
def quad(a, b, c, d):
    for t in ((a, b, c), (a, c, d)):
        out.append("facet normal 0 0 0\nouter loop")
        out.extend("vertex %g %g %g" % v for v in t)
        out.append("endloop\nendfacet")
s = 20.0 / n
for i in range(n):
    for j in range(n):
        x0, x1, y0, y1 = i * s, (i + 1) * s, j * s, (j + 1) * s
        quad((x0, y0, 0), (x0, y1, 0), (x1, y1, 0), (x1, y0, 0))
        quad((x0, y0, 20), (x1, y0, 20), (x1, y1, 20), (x0, y1, 20))
        quad((x0, 0, y0), (x1, 0, y0), (x1, 0, y1), (x0, 0, y1))
        quad((x0, 20, y0), (x0, 20, y1), (x1, 20, y1), (x1, 20, y0))
        quad((0, x0, y0), (0, x0, y1), (0, x1, y1), (0, x1, y0))
        quad((20, x0, y0), (20, x1, y0), (20, x1, y1), (20, x0, y1))
out.append("endsolid box")
print("\n".join(out))
PY
}
tetra > tetra.stl
grid_box > box.stl
BAD=$(printf 'part-\xff.stl'); tetra > "$BAD"

previous() { mkdir -p "$1"; "$L" --datadir dd --export-3mf -o "$1/project.3mf" tetra.stl > /dev/null 2>&1 \
    || die "cannot write the previous project"; sha256sum < "$1/project.3mf" | cut -c1-16; }
state() { # <file> <previous hash>
  if [ ! -e "$1" ]; then echo "missing";
  else h=$(sha256sum < "$1" | cut -c1-16); [ "$h" = "$2" ] && echo "intact ($h)" || echo "CHANGED ($h, $(stat -c %s "$1") bytes)"; fi; }
run() { # <name> <dir> <command...>: runs, then records the exit code, messages and the file state
  name=$1 dir=$2; shift 2; prev=$(previous "$dir")
  ( "$@" ) > $name.out 2> $name.err; rc=$?
  {
    echo "## $name"
    echo "exit code: $rc"
    echo "previous project file: $(state "$dir/project.3mf" "$prev")"
    echo "files in the folder: $(ls -A "$dir" | tr '\n' ' ')"
    echo "messages:"
    cat $name.out $name.err | grep -v '^\[.*\] \[error\] \[\(stlinit\|BedGeometry\|ProjectDirectoryStorage\)' \
      | grep -va 'D-Bus\|dbus' | sed "s|$W|<dir>|g" | LC_ALL=C sed 's/[\x80-\xff]/?/g' | cut -c1-220 | sed 's/^/    /'
    echo
  } >> "$OUT/summary.md"
}

{ echo "# Command line: --export-3mf over an existing project file"; echo; echo "\`id -u\` in the test environment: $(id -u)"; echo; } > "$OUT/summary.md"

# 1. An object which cannot be stored: the object is named after a file name which is not UTF-8.
run invalid_name name "$L" --datadir dd --export-3mf -o name/project.3mf "$BAD"

# 2. The disk gets full while the project is written (a file size limit; SIGXFSZ ignored, so the
#    write fails with EFBIG as on a full disk).
run full_disk full bash -c 'trap "" XFSZ; ulimit -f 8; exec "$0" --datadir dd --export-3mf -o full/project.3mf box.stl' "$L"

# 3. A folder which may not be written (the file itself is writable).
prev_ro=$(previous ro); chmod a-w ro
( "$L" --datadir dd --export-3mf -o ro/project.3mf box.stl ) > ro.out 2> ro.err; rc=$?
chmod u+w ro
{ echo "## read_only_folder"; echo "exit code: $rc"; echo "previous project file: $(state ro/project.3mf "$prev_ro")";
  echo "files in the folder: $(ls -A ro | tr '\n' ' ')"; echo "messages:";
  cat ro.out ro.err | grep -v '^\[.*\] \[error\] \[\(stlinit\|BedGeometry\|ProjectDirectoryStorage\)' | grep -va 'D-Bus\|dbus' \
    | sed "s|$W|<dir>|g" | cut -c1-220 | sed 's/^/    /'; echo; } >> "$OUT/summary.md"

# 4. A save which works replaces the file and leaves nothing else behind.
run success ok "$L" --datadir dd --export-3mf -o ok/project.3mf box.stl
echo "permissions of a new project file: $(rm -f new.3mf; "$L" --datadir dd --export-3mf -o new.3mf tetra.stl >/dev/null 2>&1; stat -c %a new.3mf) (umask $(umask))" >> "$OUT/summary.md"
