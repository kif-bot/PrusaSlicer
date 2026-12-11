#!/usr/bin/env python3
"""Analyze where the moves between objects land relative to the object label blocks of a G-code file,
and simulate cancelling objects.

Usage: python3 -B analyze_labels.py <file.gcode> [--json out.json] [--excerpts out.txt]

Label blocks:
  firmware  : `M486 S<id>` opens the block of object <id>, `M486 S-1` closes it.
  octoprint : `; printing object <name>` opens, `; stop printing object <name>` closes.
The definitions in the header (before the first ;LAYER_CHANGE) are ignored.

Every motion line is classified (extrude, retract, deretract, wipe, travel_xy, travel_z, travel_xyz).
A "transition" is the run of lines between the last extrusion of one object and the first extrusion of the
next object. For every line of a transition the report gives the block it is in: the previous object ("prev"),
no object ("none") or the next object ("next").

Cancel simulation. Marlin-based firmware (the Prusa Buddy firmware included) skips the axis words of every
G0/G1/G2/G3 while the active object is cancelled: X, Y, Z and E stay where they are, the move is a no-op.
Other commands (temperatures, fan, custom G-code, G92) still run. The simulation cancels one object at a time,
either before it starts ("whole") or at the middle of its extrusion lines ("mid"), and checks the first executed
extrusion after every skipped stretch:
  - xy_err : distance between the simulated and the nominal nozzle position before that extrusion. A non-zero
             value means an extruding move starts from the wrong place: it draws a line across the bed.
  - z_err  : simulated minus nominal Z before that extrusion.
  - e_err  : simulated minus nominal retraction state (sum of the E of non-extruding moves) before that
             extrusion; positive = extra priming (blob), negative = the nozzle is not primed.
For the first executed XY travel after the skipped stretch the report also gives the simulated Z and the
highest Z extruded so far (a travel below it can hit an already printed object, which matters for sequential
printing).
For octoprint labels two variants are simulated: "stoptags" (the stop comment ends skipping, like M486 S-1) and
"nostop" (skipping lasts until the next start comment, the default of the OctoPrint Cancelobject plugin). The
plugin skips whole lines; this simulation only skips the motion, which is what matters for positions.
"""
import argparse
import json
import math
import re
import sys

RE_M486 = re.compile(r"^M486\s+S(-?\d+)")
RE_OCTO_START = re.compile(r"^; printing object (.+?)\s*$")
RE_OCTO_STOP = re.compile(r"^; stop printing object (.+?)\s*$")
RE_WORD = re.compile(r"([XYZEFIJR])\s*(-?\d*\.?\d+)")
EPS = 1e-4


def parse(path):
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    recs = []
    pos = {"X": 0.0, "Y": 0.0, "Z": 0.0}
    relative_e = True
    label = None
    style = None
    in_body = False
    role = None
    for i, raw in enumerate(lines, 1):
        line = raw.strip()
        code = line.split(";", 1)[0].strip()
        rec = {"n": i, "text": raw, "cls": None, "label_event": None}
        if line.startswith(";LAYER_CHANGE"):
            in_body = True
        if line.startswith(";TYPE:"):
            role = line[6:]
        m = RE_M486.match(code)
        if m and in_body:
            style = "firmware"
            v = int(m.group(1))
            label = None if v < 0 else str(v)
            rec["label_event"] = "stop" if v < 0 else "start"
        mo = RE_OCTO_START.match(line)
        ms = RE_OCTO_STOP.match(line)
        if ms and in_body:
            style = "octoprint"
            label = None
            rec["label_event"] = "stop"
        elif mo and in_body:
            style = "octoprint"
            label = mo.group(1).split(" id:")[0]
            rec["label_event"] = "start"
        if code.startswith("M83"):
            relative_e = True
        elif code.startswith("M82"):
            relative_e = False
        rec["label"] = label
        rec["role"] = role
        cmd = code.split()[0] if code else ""
        if cmd in ("G0", "G1", "G2", "G3"):
            words = dict((k, float(v)) for k, v in RE_WORD.findall(code))
            before = dict(pos)
            for a in "XYZ":
                if a in words:
                    pos[a] = words[a]
            e = words.get("E", 0.0) if relative_e else None
            moves_xy = abs(pos["X"] - before["X"]) > EPS or abs(pos["Y"] - before["Y"]) > EPS
            moves_z = abs(pos["Z"] - before["Z"]) > EPS or ("Z" in words and not moves_xy)
            if e is not None and e > EPS and moves_xy:
                cls = "extrude"
            elif e is not None and e < -EPS and moves_xy:
                cls = "wipe"
            elif e is not None and e < -EPS:
                cls = "retract"
            elif e is not None and e > EPS:
                cls = "deretract"
            elif moves_xy and moves_z:
                cls = "travel_xyz"
            elif moves_xy:
                cls = "travel_xy"
            elif "Z" in words:
                cls = "travel_z"
            else:
                cls = "feedrate"
            rec.update(cls=cls, before=before, after=dict(pos), e=e or 0.0, words=words)
        elif cmd == "G92":
            rec["cls"] = "g92"
        elif cmd in ("M104", "M109", "M140", "M190"):
            rec["cls"] = "temperature"
        elif "E30_BETWEEN_OBJECTS_GCODE" in line:
            rec["cls"] = "between_objects_gcode"
        # Markers of the custom G-code used by the test matrix (see run_matrix.sh).
        if "E30_LAYER_GCODE_PARK" in line:
            rec["cls"] = "layer_gcode_move"
        elif "E30_BEFORE_LAYER_GCODE" in line:
            rec["cls"] = "before_layer_gcode"
        recs.append(rec)
        if not relative_e:
            raise SystemExit("absolute E is not supported by this analyzer")
    return recs, style


def transitions(recs):
    """Runs of lines between extrusions of two different objects."""
    out = []
    last_ext = None  # index of the last extrusion line
    for idx, r in enumerate(recs):
        if r["cls"] != "extrude" or r["label"] is None:
            continue
        if last_ext is not None and recs[last_ext]["label"] != r["label"]:
            prev, nxt = recs[last_ext]["label"], r["label"]
            seg = recs[last_ext + 1: idx + 1]
            kind = "same_layer"
            if any(s["text"].startswith(";LAYER_CHANGE") for s in seg):
                kind = "layer_change"
            if any(s["cls"] == "between_objects_gcode" for s in seg) or r["before"]["Z"] + 0.5 < recs[last_ext]["after"]["Z"]:
                kind = "next_sequential_object"
            out.append({"prev": prev, "next": nxt, "start": last_ext, "end": idx, "kind": kind})
        last_ext = idx
    return out


def where(rec, prev, nxt):
    if rec["label"] is None:
        return "none"
    if rec["label"] == prev:
        return "prev"
    if rec["label"] == nxt:
        return "next"
    return "other"


def summarize_transitions(recs, trs):
    cats = ("retract", "wipe", "deretract", "travel_xy", "travel_z", "travel_xyz", "between_objects_gcode", "temperature",
            "layer_gcode_move", "before_layer_gcode")
    summary = {}
    for t in trs:
        s = summary.setdefault(t["kind"], {"count": 0, "lines": {}})
        s["count"] += 1
        for r in recs[t["start"] + 1: t["end"]]:
            if r["cls"] in cats:
                key = r["cls"]
                w = where(r, t["prev"], t["next"])
                s["lines"].setdefault(key, {}).setdefault(w, 0)
                s["lines"][key][w] += 1
        # The XY travel which ends at the first point of the next object: in which block is it?
        last_xy = None
        for r in recs[t["start"] + 1: t["end"]]:
            if r["cls"] in ("travel_xy", "travel_xyz"):
                last_xy = r
        if last_xy is not None:
            w = where(last_xy, t["prev"], t["next"])
            s.setdefault("final_xy_travel", {}).setdefault(w, 0)
            s["final_xy_travel"][w] += 1
        # Compressed order of the line classes with their block, e.g. "retract@prev travel_xyz@prev travel_z@next".
        sig = []
        for r in recs[t["start"] + 1: t["end"]]:
            if r["cls"] in cats or r["label_event"]:
                item = (r["label_event"] + "_label") if r["label_event"] else r["cls"]
                item += "@" + where(r, t["prev"], t["next"])
                if sig and sig[-1][0] == item:
                    sig[-1][1] += 1
                else:
                    sig.append([item, 1])
        key = " ".join(i if c == 1 else f"{i}x{c}" for i, c in sig)
        s.setdefault("signatures", {}).setdefault(key, 0)
        s["signatures"][key] += 1
    return summary


def object_lines(recs, label):
    return [i for i, r in enumerate(recs) if r["cls"] == "extrude" and r["label"] == label]


def simulate(recs, style, cancelled, cancel_from, stop_ends_skip=True):
    """Cancel object `cancelled` from line index `cancel_from` on. Returns a list of findings."""
    pos = {"X": 0.0, "Y": 0.0, "Z": 0.0}
    r_sim = 0.0
    r_nom = 0.0
    active = None
    skipping = False
    skipped_motion = 0
    pending_xy_check = False
    max_ext_z = 0.0
    findings = []
    for idx, r in enumerate(recs):
        ev = r["label_event"]
        if ev == "start":
            active = r["label"]
        elif ev == "stop":
            active = None
        if ev == "start" or (ev == "stop" and stop_ends_skip) or idx == cancel_from:
            skipping = active == cancelled and idx >= cancel_from
        if r.get("before") is None:
            continue
        nominal_before = r["before"]
        is_ext = r["cls"] == "extrude"
        if not is_ext:
            r_nom += r["e"]
        if skipping:
            skipped_motion += 1
            pending_xy_check = True
            continue
        if pending_xy_check and r["cls"] in ("travel_xy", "travel_xyz"):
            findings.append({
                "type": "first_xy_travel_after_skip", "line": r["n"],
                "z_sim": round(pos["Z"], 3), "max_extruded_z": round(max_ext_z, 3),
            })
            pending_xy_check = False
        if is_ext and skipped_motion:
            xy_err = math.hypot(pos["X"] - nominal_before["X"], pos["Y"] - nominal_before["Y"])
            findings.append({
                "type": "first_extrusion_after_skip", "line": r["n"], "object": r["label"],
                "xy_err": round(xy_err, 3), "z_err": round(pos["Z"] - nominal_before["Z"], 3),
                "e_err": round(r_sim - r_nom, 3), "skipped_motion_lines": skipped_motion,
                "text": r["text"].strip(),
            })
            skipped_motion = 0
            pending_xy_check = False
        for a in "XYZ":
            if a in r["words"]:
                pos[a] = r["words"][a]
        if is_ext:
            max_ext_z = max(max_ext_z, pos["Z"])
        else:
            r_sim += r["e"]
    return findings


def cancel_report(recs, style):
    labels = []
    for r in recs:
        if r["cls"] == "extrude" and r["label"] is not None and r["label"] not in labels:
            labels.append(r["label"])
    variants = [("stoptags", True)] if style == "firmware" else [("stoptags", True), ("nostop", False)]
    out = []
    for name, stop_ends in variants:
        for lab in labels:
            ext = object_lines(recs, lab)
            for when, start in (("whole", 0), ("mid", ext[len(ext) // 2])):
                f = simulate(recs, style, lab, start, stop_ends)
                ext_f = [x for x in f if x["type"] == "first_extrusion_after_skip"]
                bad = [x for x in ext_f if x["xy_err"] > 0.05 or abs(x["z_err"]) > 0.05 or abs(x["e_err"]) > 0.05]
                xy = [x for x in f if x["type"] == "first_xy_travel_after_skip"]
                low = [x for x in xy if x["z_sim"] + 0.05 < x["max_extruded_z"]]
                out.append({
                    "variant": name, "cancelled": lab, "when": when,
                    "resumes": len(ext_f), "bad_resumes": len(bad),
                    "max_xy_err": max([x["xy_err"] for x in ext_f], default=0.0),
                    "max_abs_e_err": max([abs(x["e_err"]) for x in ext_f], default=0.0),
                    "low_xy_travels": len(low),
                    "example_bad": bad[0] if bad else None,
                    "example_low": low[0] if low else None,
                })
    return out


def brim_report(recs):
    """Where the skirt/brim extrusions are: their block and which object they surround, in print order."""
    boxes = {}
    for r in recs:
        if r["cls"] == "extrude" and r["label"] is not None:
            b = boxes.setdefault(r["label"], [1e9, 1e9, -1e9, -1e9])
            for p in (r["before"], r["after"]):
                b[0] = min(b[0], p["X"]); b[1] = min(b[1], p["Y"])
                b[2] = max(b[2], p["X"]); b[3] = max(b[3], p["Y"])
    def nearest(p):
        best, bd = None, 1e18
        for lab, b in boxes.items():
            cx, cy = (b[0] + b[2]) / 2, (b[1] + b[3]) / 2
            d = (p["X"] - cx) ** 2 + (p["Y"] - cy) ** 2
            if d < bd:
                best, bd = lab, d
        return best
    seq = []  # print order of (what, object) runs
    for r in recs:
        if r["cls"] != "extrude":
            continue
        is_brim = r["role"] is not None and ("Skirt" in r["role"] or "Brim" in r["role"])
        what = ("brim of " + str(nearest(r["after"])) + " in block " + str(r["label"])) if is_brim else ("object " + str(r["label"]))
        if not seq or seq[-1][0] != what:
            seq.append([what, 1, r["n"]])
        else:
            seq[-1][1] += 1
    brim_lines = sum(c for w, c, n in seq if w.startswith("brim"))
    return {"brim_extrusion_lines": brim_lines, "order": [{"what": w, "lines": c, "first_line": n} for w, c, n in seq]}


def excerpt(recs, t, max_lines=45):
    out = [f"--- transition {t['kind']}: object {t['prev']} -> object {t['next']} (lines {recs[t['start']]['n']}..{recs[t['end']]['n']})"]
    seg = recs[t["start"]: t["end"] + 1]
    if len(seg) > max_lines:
        seg = seg[:5] + [None] + seg[-(max_lines - 6):]
    for r in seg:
        if r is None:
            out.append("        ...")
            continue
        w = where(r, t["prev"], t["next"])
        tag = {"prev": "[prev]", "next": "[next]", "none": "[none]", "other": "[othr]"}[w]
        out.append(f"{r['n']:6d} {tag} {r['text']}")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("gcode")
    ap.add_argument("--json")
    ap.add_argument("--excerpts")
    a = ap.parse_args()
    recs, style = parse(a.gcode)
    trs = transitions(recs)
    rep = {
        "file": a.gcode.rsplit("/", 1)[-1],
        "label_style": style,
        "transitions": summarize_transitions(recs, trs),
        "cancel": cancel_report(recs, style),
        "brim": brim_report(recs),
    }
    if a.json:
        json.dump(rep, open(a.json, "w"), indent=1)
    if a.excerpts:
        seen = set()
        with open(a.excerpts, "w") as f:
            for t in trs:
                if t["kind"] in seen:
                    continue
                seen.add(t["kind"])
                f.write(excerpt(recs, t) + "\n\n")
    json.dump(rep, sys.stdout, indent=1)


if __name__ == "__main__":
    main()
