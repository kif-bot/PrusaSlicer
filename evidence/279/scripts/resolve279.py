#!/usr/bin/env python3
"""Resolve and summarize the #279 Clipper profile of one run (standard library only).

Usage: resolve279.py <label> <prof file> <dir of nm -C -n outputs, one <module>.txt per module> [wall s]
The profile (written by the job-only instrumentation of clipper.cpp) holds thread-CPU totals of
Clipper::ExecuteInternal, JoinCommonEdges (with the relabelling of split rings and the containment
tests), FixupFirstLefts1/2/3 and the process CPU time, and the call stacks of every
ExecuteInternal whose JoinCommonEdges took more than 0.1 ms, as module+offset frames.
Prints one JSON object with the shares of the process CPU time and the callers: for each stack,
the first frame outside ClipperLib and the ClipperUtils wrappers (the slicing step).
"""
import bisect, collections, json, re, sys

WRAP = re.compile(r"ClipperLib|ClipperUtils|clipper_do|_clipper|clipper_union|PolyTreeToExPolygons|"
                  r"^std::|^tbb::|__gnu_cxx|^void std::|^\?|^_start|__libc")


def main():
    label, prof, nmdir = sys.argv[1:4]
    wall = float(sys.argv[4]) if len(sys.argv) > 4 else None
    tables = {}

    def table(mod):
        if mod not in tables:
            syms = []
            try:
                for line in open(f"{nmdir}/{mod}.txt", errors="replace"):
                    m = re.match(r"^([0-9a-f]+) [tTwW] (.*)$", line.rstrip("\n"))
                    if m:
                        syms.append((int(m.group(1), 16), m.group(2)))
            except OSError:
                pass
            syms.sort()
            tables[mod] = ([a for a, _ in syms], syms)
        return tables[mod]

    def sym(frame):
        mod, _, off = frame.rpartition("+0x")
        addrs, syms = table(mod)
        i = bisect.bisect_right(addrs, int(off, 16)) - 1
        return syms[i][1] if i >= 0 else mod + "?"

    tot, stacks = {}, []
    for line in open(prof):
        if line.startswith("stack "):
            parts = line.split()
            stacks.append((float(parts[1]), int(parts[2]), [sym(f) for f in parts[3:]]))
        elif line.strip():
            k, v = line.split()
            tot[k] = float(v)
    cpu = tot.get("process_cpu_s") or 0
    pct = lambda v: round(100.0 * v / cpu, 2) if cpu else None
    callers, steps = collections.Counter(), collections.Counter()
    for ns, n, frames in stacks:
        names = [re.sub(r"\(.*$", "", f) for f in frames]
        outside = [f for f in names if not WRAP.search(f)]
        callers[outside[0] if outside else "?"] += ns
        # The slicing step: the first Slic3r frame that names a Print/PrintObject/Layer step.
        step = next((f for f in outside if re.search(r"PrintObject|Print::|Layer|Fill|Perimeter|Support|GCode|Brim|Skirt|TriangleMesh|slice", f)), "?")
        steps[step] += ns
    out = {
        "label": label, "wall_s": wall, "process_cpu_s": cpu,
        "clipper_execute_s": tot.get("exec_s"), "clipper_execute_pct": pct(tot.get("exec_s", 0)),
        "JoinCommonEdges_s": tot.get("jce_s"), "JoinCommonEdges_pct": pct(tot.get("jce_s", 0)),
        "  split_relabel(UpdateOutPtIdxs)_pct": pct(tot.get("split_upd_s", 0)),
        "  split_containment(Poly2ContainsPoly1 in JoinCommonEdges)_pct": pct(tot.get("p2c_site1_s", 0)),
        "FixupFirstLefts1/2/3_pct": [pct(tot.get(f"fix{i}_s", 0)) for i in (1, 2, 3)],
        "FixupFirstLefts_calls": [int(tot.get(f"fix{i}_n", 0)) for i in (1, 2, 3)],
        "Poly2ContainsPoly1_in_fixups_pct": pct(tot.get("p2c_site2_s", 0)),
        "DoSimplePolygons_pct": pct(tot.get("simple_s", 0)),
        "splits": int(tot.get("split_n", 0)), "executes": int(tot.get("exec_n", 0)),
        "JoinCommonEdges_attributed_pct_of_jce": round(100.0 * tot.get("stacked_jce_s", 0) / tot["jce_s"], 1) if tot.get("jce_s") else None,
        "callers_pct_of_cpu": [[c, pct(v)] for c, v in callers.most_common(10)],
        "steps_pct_of_cpu": [[c, pct(v)] for c, v in steps.most_common(8)],
    }
    print(json.dumps(out))


if __name__ == "__main__":
    main()
