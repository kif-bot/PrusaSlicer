#!/usr/bin/env python3
"""Peak RSS and peak VmSize (MB) per run from the bounded.py samples (<label>.rss: seconds, RSS MB,
VmSize MB of the process tree), joined with exit code, time and bad_alloc from runs.jsonl.

Usage: peaks.py <results/runN>...
"""
import json
import os
import sys

for d in sys.argv[1:]:
    runs = {}
    with open(os.path.join(d, "runs.jsonl")) as f:
        for line in f:
            r = json.loads(line)
            runs[r["label"]] = r
    for label, r in runs.items():
        p = os.path.join(d, "samples", label + ".rss")
        rss = vm = 0
        if os.path.exists(p):
            with open(p) as f:
                for line in f:
                    _, a, b = line.split()
                    rss, vm = max(rss, int(a)), max(vm, int(b))
        print(f"{os.path.basename(d)}\t{label}\texit {r['exit']}\t{r['elapsed_s']:.0f} s\t"
              f"RSS {rss / 1024:.1f} GB\tVmSize {vm / 1024:.1f} GB\tbad_alloc {r.get('bad_alloc')}")
