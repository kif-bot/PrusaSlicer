#!/usr/bin/env bash
# The text tool edit of surface-without-part.sh with no installed font: fontconfig lists no font.
# Usage: no-installed-font.sh <out dir>
OUT=$1; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
cat > "$OUT/fonts.conf" <<'XML'
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "fonts.dtd">
<fontconfig><cachedir>FCCACHE</cachedir></fontconfig>
XML
mkdir -p "$OUT/fc-cache"; sed -i "s|FCCACHE|$OUT/fc-cache|" "$OUT/fonts.conf"
export FONTCONFIG_FILE="$OUT/fonts.conf"
fc-list | wc -l > "$OUT/installed-fonts.txt"
bash "$(dirname "$0")/surface-without-part.sh" "$OUT"
