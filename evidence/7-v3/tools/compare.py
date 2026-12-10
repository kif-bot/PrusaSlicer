#!/usr/bin/env python3
"""Compare the V3 corpus results of PrusaSlicer 2.9.7 and 3.0.

Usage: compare.py <corpus dir> <2.9.7 output dir> <3.0 output dir> <summary.json> <table.md>

Per layout it compares:
  * the collision verdict of the layout as given (2.9.7: the comparison driver, which runs the
    same check as the 2.9.7 GUI; 3.0: the CLI warning, and the exit code of
    --fail-on-sequential-collision);
  * the G-code print order of the layout as given;
  * the sequential arrange, run twice on each side (2.9.7: the GUI arrange through the driver;
    3.0: the CLI arrange): bed count, collision verdict after arrange, per-bed print order and
    object positions, and whether run 1 and run 2 agree.
Positions are the centres of the object outlines in the "; objects_info" G-code comment, so both
sides are measured the same way.
"""

import glob
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gcode_order  # noqa: E402

CRASH = re.compile(r"crash into (.+?) while printing (.+?)\.\s*$")
TOL = 0.15  # mm


def base(name):
    """Object name without the instance suffix and the .stl extension."""
    name = re.sub(r" id:\d+ copy \d+$", "", name)
    return name[:-4] if name.endswith(".stl") else name


def exit_code(log):
    try:
        lines = [l for l in open(log, errors="replace") if l.startswith("exit ")]
        return int(lines[-1].split()[1]) if lines else None
    except FileNotFoundError:
        return None


def crashes(log):
    try:
        return sorted({f"{m.group(1)}|{m.group(2)}" for m in map(CRASH.search, open(log, errors="replace")) if m})
    except FileNotFoundError:
        return None


def gcodes(pattern):
    """G-code files of one slice, in bed order."""
    def bed(path):
        m = re.search(r"_bed(\d+)\.gcode$", path)
        return int(m.group(1)) if m else 0
    return sorted(glob.glob(pattern), key=bed)


def bed_summary(paths):
    beds = []
    for p in paths:
        g = gcode_order.parse(p)
        beds.append({
            "order": [base(n) for n in g["order"]],
            "positions": sorted((base(n), xy[0], xy[1]) for n, xy in g["positions"].items()),
        })
    return beds


def same_positions(a, b):
    if len(a) != len(b):
        return False
    return all(x[0] == y[0] and abs(x[1] - y[1]) <= TOL and abs(x[2] - y[2]) <= TOL for x, y in zip(a, b))


def same_beds(a, b, names=True):
    if a is None or b is None or len(a) != len(b):
        return False
    for x, y in zip(a, b):
        if names and x["order"] != y["order"]:
            return False
        if not same_positions(x["positions"], y["positions"]):
            return False
    return True


def side297(out, L):
    r = {}
    d1 = json.load(open(f"{out}/{L}.driver1.json"))
    d2 = json.load(open(f"{out}/{L}.driver2.json"))
    r["verdict"] = sorted(v for v in d1["input"]["verdict"].values() if v != "none")
    r["order_as_given"] = [base(n) for n in gcode_order.parse(f"{out}/{L}.asis.gcode")["order"]] \
        if os.path.exists(f"{out}/{L}.asis.gcode") else None
    r["asis_exit"] = exit_code(f"{out}/{L}.asis.log")
    arr = []
    for d in (d1, d2):
        a = d["arrange"]
        arr.append({
            "ok": a["ok"], "beds": a["beds"],
            "verdict": sorted(v for v in a["verdict"].values() if v != "none"),
            "instances": [(o["name"], i["bed"], i["x"], i["y"], i["rot_z_deg"]) for o in a["objects"] for i in o["instances"]],
        })
    r["arrange"] = arr[0]
    r["arrange_stable"] = arr[0]["instances"] == arr[1]["instances"] and arr[0]["beds"] == arr[1]["beds"]
    paths = sorted(glob.glob(f"{out}/{L}.arr1-bed*.gcode"), key=lambda p: int(re.search(r"bed(\d+)\.gcode$", p).group(1)))
    r["arrange_gcode_exit"] = [exit_code(p[:-6] + ".log") for p in paths]
    r["arrange_beds"] = bed_summary(paths)
    r["cli_arrange_exit"] = exit_code(f"{out}/{L}.cliarr.log")
    return r


def side30(out, L, project):
    r = {}
    asis = "project" if project else "asis"
    r["verdict"] = crashes(f"{out}/{L}.{asis}.log")
    r["asis_exit"] = exit_code(f"{out}/{L}.{asis}.log")
    r["strict_exit"] = exit_code(f"{out}/{L}.{'project-strict' if project else 'strict'}.log")
    if project:
        r["profiles_asis_exit"] = exit_code(f"{out}/{L}.asis.log")
    r["order_as_given"] = [n for b in bed_summary(gcodes(f"{out}/{L}.{asis}/*.gcode")) for n in b["order"]]
    runs = []
    for R in (1, 2):
        runs.append({
            "arrange_exit": exit_code(f"{out}/{L}.arr{R}.log"),
            "slice_exit": exit_code(f"{out}/{L}.arr{R}.slice.log"),
            "verdict": crashes(f"{out}/{L}.arr{R}.slice.log"),
            "beds": bed_summary(gcodes(f"{out}/{L}.arr{R}/*.gcode")),
        })
    r["arrange"] = runs[0]
    r["arrange_stable"] = same_beds(runs[0]["beds"], runs[1]["beds"])
    return r


def main():
    corpus, out297, out30, summary, table = sys.argv[1:6]
    layouts = json.load(open(f"{corpus}/layouts.json"))
    rows, res = [], []
    for lay in layouts:
        L = lay["name"]
        project = L.startswith("issue")
        a, b = side297(out297, L), side30(out30, L, project)
        cmp = {
            "verdict_same": (len(a["verdict"]) > 0) == (len(b["verdict"] or []) > 0),
            "verdict_pair_same": a["verdict"] == b["verdict"],
            "strict_consistent": b["strict_exit"] == (3 if b["verdict"] else 0),
            "order_as_given_same": a["order_as_given"] == b["order_as_given"],
            "arrange_beds_same": a["arrange"]["beds"] == len(b["arrange"]["beds"]),
            "arrange_order_same": [x["order"] for x in a["arrange_beds"]] == [x["order"] for x in b["arrange"]["beds"]],
            "arrange_positions_same": same_beds(a["arrange_beds"], b["arrange"]["beds"], names=False),
        }
        res.append({"layout": L, "printer": lay["printer"], "note": lay.get("note", ""), "2.9.7": a, "3.0": b, "compare": cmp})

        def v(x):
            return ", ".join(p.replace("|", " / ") for p in x) if x else "none"
        def arr297():
            s = f"{a['arrange']['beds']} bed(s), {'valid' if not a['arrange']['verdict'] else 'COLLISION'}"
            return s + ("" if a["arrange_stable"] else ", UNSTABLE")
        def arr30():
            s = f"{len(b['arrange']['beds'])} bed(s), {'valid' if not b['arrange']['verdict'] else 'COLLISION'}"
            if b["arrange"]["arrange_exit"] != 0 or b["arrange"]["slice_exit"] != 0:
                s += f", exit {b['arrange']['arrange_exit']}/{b['arrange']['slice_exit']}"
            return s + ("" if b["arrange_stable"] else ", UNSTABLE")
        same = []
        same.append("verdict " + ("=" if cmp["verdict_pair_same"] else ("~" if cmp["verdict_same"] else "≠")))
        same.append("order " + ("=" if cmp["order_as_given_same"] else "≠"))
        same.append("arrange " + ("=" if cmp["arrange_beds_same"] and cmp["arrange_order_same"] and cmp["arrange_positions_same"]
                                  else ("order=" if cmp["arrange_beds_same"] and cmp["arrange_order_same"] else "≠")))
        rows.append(f"| `{L}` | {lay['printer']} | {v(a['verdict'])} | {v(b['verdict'])} (strict exit {b['strict_exit']}) "
                    f"| {arr297()} | {arr30()} | {'; '.join(same)} |")
    json.dump(res, open(summary, "w"), indent=1)
    with open(table, "w") as f:
        f.write("| Layout | Printer | 2.9.7 verdict as given | 3.0 verdict as given | 2.9.7 arrange | 3.0 arrange | Comparison |\n")
        f.write("|---|---|---|---|---|---|---|\n")
        f.write("\n".join(rows) + "\n")


if __name__ == "__main__":
    main()
