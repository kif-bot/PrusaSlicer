#!/usr/bin/env python3
"""Classify the address space in a /proc/<pid>/maps copy.

Usage: maps_summary.py <maps file>...
Prints, per file, the MB in: malloc arena heaps (anonymous 64 MB-aligned blocks of 64 MB, the
readable part and the PROT_NONE reserve together), thread stacks (anonymous 8 MB block after a
4 KB guard), other anonymous rw, other anonymous PROT_NONE reservations, [heap], and file mappings
(largest files by name, without directories).
"""
import os
import sys
from collections import defaultdict

MB = 1 << 20
ARENA = 64 * MB


def parse(path):
    rows = []
    with open(path) as f:
        for line in f:
            parts = line.split(None, 5)
            lo, hi = (int(x, 16) for x in parts[0].split("-"))
            name = parts[5].strip() if len(parts) > 5 else ""
            rows.append((lo, hi, parts[1], name))
    return rows


def summarize(path):
    rows = parse(path)
    cat = defaultdict(int)
    files = defaultdict(int)
    arenas = stacks = 0
    i = 0
    while i < len(rows):
        lo, hi, perm, name = rows[i]
        size = hi - lo
        if name.startswith("/"):
            files[os.path.basename(name)] += size
            cat["file mappings"] += size
        elif name == "[heap]":
            cat["[heap] (main arena)"] += size
        elif name.startswith("["):
            cat[name] += size
        elif lo % ARENA == 0 and perm.startswith("rw"):
            # arena heap: rw part, maybe followed by its ---p reserve up to 64 MB
            total = size
            j = i + 1
            while j < len(rows) and rows[j][3] == "" and rows[j][0] == rows[j - 1][1] and rows[j][1] - lo <= ARENA and rows[j][2].startswith("---"):
                total += rows[j][1] - rows[j][0]
                j += 1
            if total == ARENA:
                cat["malloc arena heaps (64 MB each)"] += total
                arenas += 1
                i = j
                continue
            cat["anonymous rw"] += size
        elif lo % ARENA == 0 and perm.startswith("---") and size <= ARENA:
            cat["malloc arena heaps (64 MB each)"] += size
            arenas += 1
        elif perm.startswith("---") and size == 4096 and i + 1 < len(rows) and rows[i + 1][3] == "" \
                and rows[i + 1][0] == hi and rows[i + 1][1] - rows[i + 1][0] in (8 * MB - 4096, 8 * MB, 8 * MB + 4096, 2 * MB - 4096, 2 * MB, 4 * MB - 4096, 4 * MB):
            cat["thread stacks"] += size + rows[i + 1][1] - rows[i + 1][0]
            stacks += 1
            i += 2
            continue
        elif perm.startswith("---"):
            cat["anonymous PROT_NONE"] += size
        else:
            cat["anonymous rw"] += size
        i += 1
    total = sum(cat.values())
    print(f"== {os.path.basename(path)}: total {total / MB:.0f} MB, {arenas} arena heaps, {stacks} thread stacks")
    for k, v in sorted(cat.items(), key=lambda kv: -kv[1]):
        if v >= MB:
            print(f"  {k:36s} {v / MB:9.0f} MB")
    for k, v in sorted(files.items(), key=lambda kv: -kv[1])[:8]:
        print(f"    file {k:31s} {v / MB:9.0f} MB")


for p in sys.argv[1:]:
    summarize(p)
