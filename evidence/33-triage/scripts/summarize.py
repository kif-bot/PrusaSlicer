#!/usr/bin/env python3
"""Summarise out30/ and out297/ into results/metrics.csv and results/summary.md.

Per case: exit, timed out, elapsed, peak RSS, G-code size, number of layers, max printed Z,
total extrusion length per main role, flagged #280 layers, and for #280 panels the layers of
the straight wall part (z 1.1 to 4.7) that carry solid infill.
Usage: python3 -B summarize.py <dir with out30/ out297/> <results dir>
"""
import csv, json, os, sys

ROLES = ["External perimeter", "Perimeter", "Overhang perimeter", "Internal infill", "Solid infill",
         "Top solid infill", "Bridge infill", "Gap fill"]


def load_jsonl(path):
    out = {}
    if os.path.exists(path):
        for line in open(path):
            line = line.strip()
            if line.startswith("{"):
                d = json.loads(line)
                out.setdefault(d["label"], {}).update(d)
    return out


def main():
    base, res = sys.argv[1], sys.argv[2]
    os.makedirs(res, exist_ok=True)
    rows = []
    for ver, d in (("3.0", "out30"), ("2.9.7", "out297")):
        p = os.path.join(base, d)
        if not os.path.isdir(p):
            continue
        runs = load_jsonl(os.path.join(p, "runs.jsonl"))
        sizes = load_jsonl(os.path.join(p, "sizes.jsonl"))
        for label, r in sorted(runs.items()):
            row = {"version": ver, "case": label, "exit": r.get("exit"), "timed_out": r.get("timed_out"),
                   "elapsed_s": r.get("elapsed_s"), "peak_rss_mb": r.get("peak_rss_mb"),
                   "bad_alloc": r.get("bad_alloc"), "printer": r.get("printer", ""),
                   "gcode_bytes": sizes.get(label, {}).get("gcode_bytes", "")}
            mj = os.path.join(p, label + ".json")
            if os.path.exists(mj):
                m = json.load(open(mj))
                row["layers"] = m["n_layers"]
                row["max_z"] = m["max_z"]
                tot = {}
                for l in m["layers"]:
                    for k, v in l["roles"].items():
                        tot[k] = tot.get(k, 0.0) + v
                for k in ROLES:
                    row[k] = round(tot.get(k, 0.0), 1)
                if label.startswith("i280_"):
                    row["solid_in_straight_wall_280"] = ";".join(
                        f"z{l['z']}:{round(l['roles'].get('Solid infill', 0.0))}" for l in m["layers"]
                        if 1.05 <= l["z"] <= 4.75 and l["roles"].get("Solid infill", 0.0) > 1.0)
                row["flagged_280"] = ";".join(f"z{f['z']}:per{f['perimeter']}/{f['perimeter_median']}:sol{f['solid']}/{f['solid_median']}" for f in m["flagged"])
            rows.append(row)
    keys = ["version", "case", "exit", "timed_out", "elapsed_s", "peak_rss_mb", "bad_alloc", "gcode_bytes",
            "layers", "max_z"] + ROLES + ["flagged_280", "solid_in_straight_wall_280"]
    with open(os.path.join(res, "metrics.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=keys, extrasaction="ignore")
        w.writeheader()
        for r in rows:
            w.writerow(r)
    with open(os.path.join(res, "summary.md"), "w") as f:
        f.write("| version | case | exit | timed out | s | peak RSS MB | G-code MB | layers | max Z | perimeter m | solid m | flagged | #280 straight-wall solid layers |\n")
        f.write("|---|---|---|---|---|---|---|---|---|---|---|---|---|\n")
        for r in rows:
            gb = r.get("gcode_bytes")
            f.write(f"| {r['version']} | {r['case']} | {r['exit']} | {r['timed_out']} | {r['elapsed_s']} | {r['peak_rss_mb']} | "
                    f"{round(gb / 1e6, 1) if isinstance(gb, int) else ''} | {r.get('layers', '')} | {r.get('max_z', '')} | "
                    f"{round((r.get('Perimeter', 0) + r.get('External perimeter', 0)) / 1000, 2) if 'Perimeter' in r else ''} | "
                    f"{round(r.get('Solid infill', 0) / 1000, 2) if 'Solid infill' in r else ''} | {len(r.get('flagged_280', '').split(';')) if r.get('flagged_280') else 0} | {r.get('solid_in_straight_wall_280', '')} |\n")
    print(open(os.path.join(res, "summary.md")).read())


if __name__ == "__main__":
    main()
