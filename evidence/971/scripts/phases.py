#!/usr/bin/env python3
"""Summarize probe.py runs at fixed phases of a command-line slicing run.

Usage: phases.py <prefix>...   (prefixes of probe.py outputs: <prefix>.ts, .log, .json)

Phases, from the timestamped log (run with --loglevel 4):
- start: the first sample at or after 1.0 s (the runtime and, on master, the OpenGL context exist);
- loaded: the last sample before "Starting the slicing process" (input loaded, before slicing);
- sliced: the first sample after "Slicing process finished" (before the G-code export);
- exported: the first sample after the last "Finished processing gcode" (G-code written);
- exit: the last sample.
Each cell is VmSize / RSS in GiB, threads, arena heaps. VmHWM of the last sample is the peak RSS.
Prints a Markdown table, then the thread names at "loaded" and at "exported".
"""
import json
import os
import sys

GIB = 1024.0


def load(prefix):
    samples = [json.loads(l) for l in open(prefix + ".ts") if l.strip()]
    marks = []
    for line in open(prefix + ".log", errors="replace"):
        t, _, rest = line.partition(" ")
        try:
            marks.append((float(t), rest))
        except ValueError:
            pass
    res = json.loads(open(prefix + ".json").read())
    return samples, marks, res


def first_mark(marks, text, last=False):
    hits = [t for t, line in marks if text in line]
    if not hits:
        return None
    return hits[-1] if last else hits[0]


def pick(samples, t, before):
    if t is None:
        return None
    if before:
        cand = [s for s in samples if s["t"] < t]
        return cand[-1] if cand else None
    cand = [s for s in samples if s["t"] >= t]
    return cand[0] if cand else None


def cell(s):
    if s is None:
        return "-"
    return f"{s['vm'] / GIB:.2f} / {s['rss'] / GIB:.2f}, {s['threads']} thr, {s['arenas']} ar"


def names_near(samples, s):
    if s is None:
        return {}
    with_names = [x for x in samples if "names" in x and x["t"] <= s["t"]]
    return with_names[-1]["names"] if with_names else {}


def main():
    print("| run | exit | wall s | start | loaded | sliced | exported | exit (last sample) | peak VmSize | peak RSS | peak threads | peak arenas |")
    print("|---|---|---|---|---|---|---|---|---|---|---|---|")
    notes = []
    for prefix in sys.argv[1:]:
        samples, marks, res = load(prefix)
        start = pick(samples, 1.0, before=False)
        loaded = pick(samples, first_mark(marks, "Starting the slicing process"), before=True)
        sliced = pick(samples, first_mark(marks, "Slicing process finished"), before=False)
        exported = pick(samples, first_mark(marks, "Finished processing gcode", last=True), before=False)
        last = samples[-1] if samples else None
        status = "bad_alloc" if res["bad_alloc"] else ("timeout" if res["timed_out"] else str(res["exit"]))
        print(
            f"| {os.path.basename(prefix)} | {status} | {res['wall_s']:.0f} | {cell(start)} | {cell(loaded)} | {cell(sliced)} "
            f"| {cell(exported)} | {cell(last)} | {res['peak_vm_mib'] / GIB:.2f} | {res['peak_hwm_mib'] / GIB:.2f} "
            f"| {res['peak_threads']} | {res['peak_arenas']} |"
        )
        notes.append((os.path.basename(prefix), names_near(samples, loaded), names_near(samples, exported or last)))
    print()
    for label, a, b in notes:
        fmt = lambda d: ", ".join(f"{v} {k}" for k, v in sorted(d.items(), key=lambda kv: -kv[1])) or "-"
        print(f"- {label}: loaded: {fmt(a)}; exported: {fmt(b)}")


if __name__ == "__main__":
    main()
