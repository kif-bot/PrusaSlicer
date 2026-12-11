#!/usr/bin/env python3
"""Flatten the summarize.py results of 3.0 and 2.9.7 into one CSV (one row per case, generator, version, layer).

Usage: python3 -B collect.py <res30.json> <res297.json> <out.csv>
"""
import csv
import json
import sys

COLS = ["case", "generator", "version", "z", "gap_mm2", "gap_blobs", "gap_max_mm2", "perim_overlap_mm2",
        "perim_overlap_max_mm2", "perim_overlap_longest_mm", "tiny_runs_lt1mm", "tiny_runs_before_touching_perimeter",
        "foldback_count", "foldback_max_mm", "perimeter_runs", "perimeter_moves", "gapfill_runs", "gapfill_len_mm",
        "ext_in_air_mm", "fid_ext_moves", "fid_perim_moves", "fid_perim_width_changes", "fid_dev_max", "fid_dev_p99"]


def rows(path, version):
    for r in json.load(open(path)):
        if r["arcdef"] or "metrics" not in r:
            continue
        fid = r.get("fidelity", {}).get("summary", {})
        for rec in r["metrics"]["records"]:
            roles = rec["roles"]
            per = [v for k, v in roles.items() if "erimeter" in k]
            gf = roles.get("Gap fill", {})
            yield {
                "case": r["case"], "generator": r["gen"], "version": version, "z": rec["z"],
                **{k: rec.get(k) for k in COLS[4:12]},
                "foldback_count": rec.get("foldback_count"), "foldback_max_mm": rec.get("foldback_max_mm"),
                "perimeter_runs": sum(v["runs"] for v in per), "perimeter_moves": sum(v["moves"] for v in per),
                "gapfill_runs": gf.get("runs", 0), "gapfill_len_mm": round(gf.get("len", 0.0), 2),
                "ext_in_air_mm": rec.get("in_air_len", {}).get("External perimeter"),
                "fid_ext_moves": fid.get("ext_moves"), "fid_perim_moves": fid.get("perim_moves"),
                "fid_perim_width_changes": fid.get("perim_width_changes"), "fid_dev_max": fid.get("dev_max"),
                "fid_dev_p99": fid.get("dev_p99"),
            }


def main():
    out = []
    out += list(rows(sys.argv[1], "3.0"))
    out += list(rows(sys.argv[2], "2.9.7"))
    out.sort(key=lambda d: (d["case"], d["generator"], d["z"], d["version"]))
    with open(sys.argv[3], "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=COLS)
        w.writeheader()
        for d in out:
            w.writerow({k: (round(v, 4) if isinstance(v, float) else v) for k, v in d.items()})
    print(f"{len(out)} rows -> {sys.argv[3]}")


if __name__ == "__main__":
    main()
