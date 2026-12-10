#!/usr/bin/env python3
"""Compares the #788 measurements of the base ("before") and the fix ("after").

Usage: compare.py <out-before> <out-after> <results dir>
Writes hulls.md, timing.md, cli.md, cli-before.tsv, cli-after.tsv and summary.json into the results dir.
"""

import json
import re
import sys
import zipfile
from pathlib import Path


def read_hulls(path):
    rows = {}
    seen = {}
    # Only the data rows: the test runner adds a few lines of its own around them. Files of the same
    # name (the objects of different layouts) are told apart by their order: a file starts with the
    # row of placement 0 at z = 0.
    for line in Path(path).read_text().splitlines():
        f = line.split("\t")
        # 14 columns from the third revision on (the number of points of the exact hull).
        if len(f) not in (13, 14) or not f[1].isdigit():
            continue
        name, tris, placement, z, npts, check, grain1, exact, obj, c_out, c_area, g_out, g_area = f[:13]
        if placement == "0" and z == "0.0":
            seen[name] = seen.get(name, 0) + 1
        mesh = name if seen[name] == 1 else f"{name} ({seen[name]})"
        rows[(mesh, placement, z)] = dict(tris=int(tris), points=int(npts), check=check, grain1=grain1,
                                          exact=exact, object=obj, check_out=float(c_out),
                                          check_area=float(c_area), grain1_out=float(g_out),
                                          grain1_area=float(g_area))
    return rows


def worst(values):
    """The largest distance outside, or "empty" when a hull was empty although the exact one was not."""
    if not values:
        return "-"
    if min(values) < 0:
        return "empty hull"
    return f"{max(values):.4f}"


def hulls(before, after, results):
    b, a = read_hulls(before / "hulls.tsv"), read_hulls(after / "hulls.tsv")
    assert b.keys() == a.keys(), "different cases"
    per_mesh = {}
    for key in sorted(b):
        mesh = key[0]
        s = per_mesh.setdefault(mesh, dict(triangles=b[key]["tris"], cases=0, check_before_ne_exact=0,
                                           check_after_ne_exact=0, check_changed=0, grain1_before_ne_exact=0,
                                           grain1_after_ne_exact=0, object_changed=0, out=[], area=[],
                                           g_out=[]))
        s["cases"] += 1
        if b[key]["check"] != b[key]["exact"]:
            s["check_before_ne_exact"] += 1
            s["out"].append(b[key]["check_out"])
            s["area"].append(b[key]["check_area"])
        if b[key]["grain1"] != b[key]["exact"]:
            s["grain1_before_ne_exact"] += 1
            s["g_out"].append(b[key]["grain1_out"])
        s["check_after_ne_exact"] += a[key]["check"] != a[key]["exact"]
        s["check_changed"] += b[key]["check"] != a[key]["check"]
        s["grain1_after_ne_exact"] += a[key]["grain1"] != a[key]["exact"]
        s["object_changed"] += b[key]["object"] != a[key]["object"]
        assert b[key]["exact"] == a[key]["exact"], "the exact hull must not change"
    lines = ["| Mesh | Triangles | Cases | Check hull ≠ exact, before | after | Largest miss, before (mm) | "
             "Missing area, before (mm²) | One triangle per range ≠ exact, before | after | "
             "Largest miss (mm) | Object hull changed |",
             "|---|---|---|---|---|---|---|---|---|---|---|"]
    counters = ("cases", "check_before_ne_exact", "check_after_ne_exact", "check_changed", "grain1_before_ne_exact",
                "grain1_after_ne_exact", "object_changed")
    total = dict.fromkeys(counters, 0)
    all_out, all_area, all_g_out = [], [], []
    for mesh, s in per_mesh.items():
        area = f"{max(s['area']):.4f}" if s["area"] else "-"
        lines.append(f"| `{mesh}` | {s['triangles']} | {s['cases']} | {s['check_before_ne_exact']} | "
                     f"{s['check_after_ne_exact']} | {worst(s['out'])} | {area} | {s['grain1_before_ne_exact']} | "
                     f"{s['grain1_after_ne_exact']} | {worst(s['g_out'])} | {s['object_changed']} |")
        for k in counters:
            total[k] += s[k]
        all_out += s["out"]
        all_area += s["area"]
        all_g_out += s["g_out"]
    area = f"{max(all_area):.4f}" if all_area else "-"
    lines.append(f"| **all {len(per_mesh)} meshes** | | {total['cases']} | {total['check_before_ne_exact']} | "
                 f"{total['check_after_ne_exact']} | {worst(all_out)} | {area} | {total['grain1_before_ne_exact']} | "
                 f"{total['grain1_after_ne_exact']} | {worst(all_g_out)} | {total['object_changed']} |")
    (results / "hulls.md").write_text("\n".join(lines) + "\n")
    return dict(meshes=len(per_mesh), check_largest_miss_before_mm=worst(all_out),
                check_largest_missing_area_before_mm2=area, grain1_largest_miss_before_mm=worst(all_g_out), **total)


def read_timing(path):
    out = {}
    for line in Path(path).read_text().splitlines():
        if line.startswith("TIMING\t"):
            _, mesh, tris, us = line.split("\t")
            out[mesh] = (int(tris), float(us))
    return out


def read_timings(side):
    """The fastest of the per-round medians, per mesh (the rounds alternate the two sides)."""
    out = {}
    for path in sorted(side.glob("timing-*.txt")):
        for mesh, (tris, us) in read_timing(path).items():
            out[mesh] = (tris, min(us, out.get(mesh, (tris, us))[1]))
    return out


def timing(before, after, results):
    b, a = read_timings(before), read_timings(after)
    lines = ["| Mesh | Triangles | Before (µs) | After (µs) | After / before |", "|---|---|---|---|---|"]
    ratios = []
    for mesh in sorted(b, key=lambda m: (b[m][0], m)):
        tb, ta = b[mesh][1], a[mesh][1]
        ratios.append(ta / tb)
        lines.append(f"| `{mesh}` | {b[mesh][0]} | {tb:.1f} | {ta:.1f} | {ta / tb:.2f} |")
    ratios.sort()
    (results / "timing.md").write_text("\n".join(lines) + "\n")
    return dict(median_ratio=round(ratios[len(ratios) // 2], 3), min_ratio=round(ratios[0], 3),
                max_ratio=round(ratios[-1], 3))


CRASH = re.compile(r"Extruder will crash into .*? while printing .*?\.")


def cli_log(path):
    if not path.exists():
        return None
    text = path.read_text(errors="replace")
    crashes = sorted(set(CRASH.findall(text)))
    exits = re.findall(r"^exit (\d+)$", text, re.M)
    return dict(exit=exits[-1] if exits else None, crashes=crashes)


def arranged(path):
    if not path.exists():
        return None
    with zipfile.ZipFile(path) as z:
        model = z.read("3D/3dmodel.model").decode()
    return re.findall(r'<item objectid="(\d+)" transform="([^"]*)"', model)


def cli(before, after, results):
    names = sorted({p.name.split(".")[0] for p in (before / "cli").glob("*.log")})
    lines = ["| Layout | Verdict (as given) | Strict exit | Project runs | Arrange 1 and 2 | Before = after |",
             "|---|---|---|---|---|---|"]
    same_all = True
    # The verdicts per run, without the logs (they hold local paths).
    verdicts = {"before": ["layout\trun\texit\tcollisions"], "after": ["layout\trun\texit\tcollisions"]}
    for name in names:
        row = {}
        same = True
        for kind in ("asis", "strict", "project", "project-strict", "arr1", "arr2", "arr1.slice", "arr2.slice"):
            lb, la = cli_log(before / "cli" / f"{name}.{kind}.log"), cli_log(after / "cli" / f"{name}.{kind}.log")
            same &= lb == la
            row[kind] = la
            for side, log in (("before", lb), ("after", la)):
                if log is not None:
                    verdicts[side].append(f"{name}\t{kind}\t{log['exit']}\t{' | '.join(log['crashes']) or '-'}")
        for run in ("arr1", "arr2"):
            same &= arranged(before / "cli" / f"{name}.{run}.3mf") == arranged(after / "cli" / f"{name}.{run}.3mf")
        same_all &= same
        verdict = "; ".join(c.replace("Extruder will crash into ", "").replace(" while printing ", " / ").rstrip(".")
                            for c in row["asis"]["crashes"]) or "none"
        project = "-" if row["project"] is None else \
            f"exit {row['project']['exit']}, strict exit {row['project-strict']['exit']}"
        arr = ", ".join(f"exit {row[k]['exit']}" + (f" ({len(row[k]['crashes'])} collisions)" if row[k]["crashes"] else "")
                        for k in ("arr1.slice", "arr2.slice") if row[k])
        lines.append(f"| `{name}` | {verdict} | {row['strict']['exit']} | {project} | {arr} | "
                     f"{'yes' if same else '**NO**'} |")
    (results / "cli.md").write_text("\n".join(lines) + "\n")
    for side, rows in verdicts.items():
        (results / f"cli-{side}.tsv").write_text("\n".join(rows) + "\n")
    return dict(layouts=len(names), all_same=same_all)


def main():
    before, after, results = map(Path, sys.argv[1:4])
    results.mkdir(parents=True, exist_ok=True)
    summary = dict(hulls=hulls(before, after, results), timing=timing(before, after, results),
                   cli=cli(before, after, results))
    (results / "summary.json").write_text(json.dumps(summary, indent=1) + "\n")
    print(json.dumps(summary, indent=1))


main()
