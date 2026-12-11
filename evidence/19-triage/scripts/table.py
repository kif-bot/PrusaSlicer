#!/usr/bin/env python3
"""Print a compact per-case table from summarize.py results. Usage: table.py res.json [arcdef]"""
import json, sys
rows = json.load(open(sys.argv[1]))
arcdef = len(sys.argv) > 2
for r in sorted(rows, key=lambda r: (r["case"], r["gen"])):
    if r["arcdef"] != arcdef:
        continue
    if "error" in r:
        print(r["case"], r["gen"], "ERROR", r["error"]); continue
    for rec in r["metrics"]["records"]:
        if r["case"].startswith("i180"):
            continue
        roles = rec["roles"]
        rs = " ".join(f"{k[:4]}:{v['runs']}r/{v['moves']}m" for k, v in sorted(roles.items()))
        print(f"{r['case']:24s} {r['gen'][:4]} z={rec['z']:<5} gap={rec.get('gap_mm2',0):7.3f}({rec.get('gap_blobs',0)},max {rec.get('gap_max_mm2',0):.3f}) "
              f"ovl={rec.get('overlap_mm2',0):7.3f}({rec.get('overlap_blobs',0)},max {rec.get('overlap_max_mm2',0):.3f}) out={rec.get('outside_mm2',0):.3f} "
              f"tiny={rec['tiny_runs_lt1mm']}/{rec['tiny_runs_before_first_long']} w=[{rec.get('perim_w_min','-')},{rec.get('perim_w_max','-')}] | {rs}")
    if r["case"].startswith("i180"):
        tot = {}
        for rec in r["metrics"]["records"]:
            for k, v in rec.get("in_air_len", {}).items():
                tot[k] = tot.get(k, 0) + v
        worst = max(r["metrics"]["records"], key=lambda rec: sum(rec.get("in_air_len", {}).values()))
        print(f"{r['case']:24s} {r['gen'][:4]} in-air total {json.dumps({k: round(v,1) for k,v in tot.items()})} worst layer z={worst['z']} {worst.get('in_air_len')}")
    if "fidelity" in r:
        f = r["fidelity"]
        print(f"{'':24s} {r['gen'][:4]} FIDELITY res={f['cfg']['gcode_resolution']} {f['summary']} wobble={f.get('wobble_max')}/{f.get('wobble_mean')}")
