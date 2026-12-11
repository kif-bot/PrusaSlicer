#!/usr/bin/env python3
"""Skirt tools per layer in a G-code, and base vs head comparison.

Counts extruded E (positive E on moves with X/Y, and on G2/G3 arcs, which carry their E like G1),
per layer (;LAYER_CHANGE), role (;TYPE:) and tool (T<n>, also indented ones from tool change
macros). Absolute (M82) and relative (M83) E and G92 E are handled.
Usage: ana.py <base.gcode> <head.gcode>
"""
import re
import sys
from collections import defaultdict

MOVE = re.compile(r"^(G[0-3])\b(.*)")
AXIS = re.compile(r"([XYZEF])(-?[0-9.]+)")
TOOL = re.compile(r"^\s*T(\d+)\s*(;.*)?$")


def parse(path):
    layers = []  # per layer: {"E": {(role, tool): e}, "tc": n, "seq": [(role, tool)] non-skirt order}
    tool, role, relative, e_abs = None, None, True, 0.0
    for raw in open(path, encoding="utf-8", errors="replace"):
        line = raw.rstrip("\n")
        if line.startswith(";LAYER_CHANGE"):
            layers.append({"E": defaultdict(float), "tc": 0, "seq": []})
            continue
        if line.startswith(";TYPE:"):
            role = line[6:].strip()
            continue
        code = line.split(";", 1)[0].strip()
        if not code:
            continue
        m = TOOL.match(code)
        if m:
            t = int(m.group(1))
            if tool is not None and t != tool and layers:
                layers[-1]["tc"] += 1
            tool = t
            continue
        if code.startswith("M83"):
            relative = True
        elif code.startswith("M82"):
            relative = False
        elif code.startswith("G92"):
            a = dict(AXIS.findall(code))
            if "E" in a:
                e_abs = float(a["E"])
        m = MOVE.match(code)
        if not m:
            continue
        a = dict(AXIS.findall(m.group(2)))
        if "E" not in a:
            continue
        e = float(a["E"])
        de = e if relative else e - e_abs
        if not relative:
            e_abs = e
        moves = m.group(1) in ("G2", "G3") or "X" in a or "Y" in a
        if de > 0 and moves and layers:
            layers[-1]["E"][(role, tool)] += de
            seq = layers[-1]["seq"]
            if role != "Skirt/Brim" and (not seq or seq[-1] != (role, tool)):
                seq.append((role, tool))
    return layers


def skirt(layer):
    return {t: e for (r, t), e in layer["E"].items() if r == "Skirt/Brim"}


def tools(layer):
    return sorted({t for (_, t) in layer["E"]})


def fmt(d):
    return " ".join("T%d:%.2f" % (t, e) for t, e in sorted(d.items())) or "-"


def report(name, layers):
    tot = defaultdict(float)
    for l in layers:
        for t, e in skirt(l).items():
            tot[t] += e
    print("%s: %d layers, %d tool changes, skirt E per tool: %s" % (
        name, len(layers), sum(l["tc"] for l in layers), fmt(tot)))


def main():
    base, head = parse(sys.argv[1]), parse(sys.argv[2])
    report("base", base)
    report("head", head)
    if len(base) != len(head):
        print("LAYER COUNT DIFFERS")
        return
    changed, other = 0, []
    for i, (b, h) in enumerate(zip(base, head)):
        sb, sh = skirt(b), skirt(h)
        if b["tc"] != h["tc"]:
            other.append("layer %d: tool changes %d -> %d" % (i, b["tc"], h["tc"]))
        if tools(b) != tools(h):
            other.append("layer %d: printing tools %s -> %s" % (i, tools(b), tools(h)))
        if b["seq"] != h["seq"]:
            other.append("layer %d: order of the non-skirt roles and tools differs" % i)
        nb = {k: v for k, v in b["E"].items() if k[0] != "Skirt/Brim"}
        nh = {k: v for k, v in h["E"].items() if k[0] != "Skirt/Brim"}
        if nb.keys() != nh.keys() or any(abs(nb[k] - nh[k]) > 1e-3 for k in nb):
            other.append("layer %d: non-skirt E per role and tool differs" % i)
        if abs(sum(sb.values()) - sum(sh.values())) > 0.02:
            other.append("layer %d: skirt E %.3f -> %.3f" % (i, sum(sb.values()), sum(sh.values())))
        if set(sb) != set(sh):
            changed += 1
            print("layer %3d tools %s: skirt base %s | head %s" % (i, tools(h), fmt(sb), fmt(sh)))
    print("layers with another skirt tool: %d" % changed)
    print("other differences: %d" % len(other))
    for o in other:
        print("  " + o)


main()
