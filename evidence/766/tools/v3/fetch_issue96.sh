#!/bin/bash
# Puts the public #96 project (the attachment of upstream `prusa3d/PrusaSlicer#15101`) into the V3
# corpus. The file has no stated licence, so the evidence keeps only this recipe: download, check
# the checksum, unpack, then add_issue96.py writes the 3MF, the STL files and the layouts.json entry.
# Usage: fetch_issue96.sh <corpus dir>   (run gen_corpus.py first; needs curl, sha256sum, unzip)
set -eu
CORPUS=$1
HERE=$(cd "$(dirname "$0")" && pwd)
URL=https://github.com/user-attachments/files/24313042/small-tree-2.zip
SHA=797d4d270946dd17188fce26d4974b75143c0500f6ef35c3cb56a156576cb0a6
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
curl -fsSL -o "$WORK/small-tree-2.zip" "$URL"
echo "$SHA  $WORK/small-tree-2.zip" | sha256sum -c --quiet
unzip -q -d "$WORK" "$WORK/small-tree-2.zip" small-tree-2.3mf
python3 -I "$HERE/add_issue96.py" "$WORK/small-tree-2.3mf" "$CORPUS"
echo "issue96-small-tree added to $CORPUS"
