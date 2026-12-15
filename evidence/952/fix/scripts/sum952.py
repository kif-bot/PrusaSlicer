#!/usr/bin/env python3
"""Summarize the #952 runs: one JSON line per run with the outcome, the ASSERT site (file
basename:line, the asserted expression and the first stack frames, function names only) when
the run aborted, and the last three plain lines of the CLI output, with any directory part
stripped (standard library only). ANSI colour codes and timestamped log lines are dropped.

Usage: sum952.py <runs.jsonl> <runs dir> <cases952.txt>
"""
import json, os, re, sys

FAILED = re.compile(r"(?:Assertion failed|Panic|Unreachable)[^:]* at ([A-Za-z0-9_]+\.(?:cpp|hpp|h)):(\d+)")
ANSI = re.compile(r"\x1b\[[0-9;]*m")
PATH = re.compile(r"(?:[A-Za-z]:)?(?:/[^\s:'\"]+)+/")


def clean(s):
    return PATH.sub("", s).strip()[:240]


def main():
    runs, rdir, cases = sys.argv[1], sys.argv[2], sys.argv[3]
    expect = dict(l.rstrip("\n").split("|", 1) for l in open(cases) if "|" in l)
    for line in open(runs):
        r = json.loads(line)
        label = r["label"]
        name, mode = label.rsplit(".", 1)
        log = os.path.join(rdir, label + ".log")
        text = open(log, errors="replace").read() if os.path.exists(log) else ""
        tfile = log + ".time"
        sig = None
        if os.path.exists(tfile):
            m = re.search(r"Command terminated by signal (\d+)", open(tfile, errors="replace").read())
            sig = int(m.group(1)) if m else None
        out = {"case": name, "mode": mode, "exit": r["exit"], "signal": sig, "timed_out": r["timed_out"],
               "elapsed_s": r["elapsed_s"], "peak_rss_mb": r["peak_rss_mb"], "expected": expect.get(name, "")}
        text = ANSI.sub("", text)
        lines = text.splitlines()
        for i, l in enumerate(lines):
            m = FAILED.search(l)
            if not m:
                continue
            out["assert_site"] = "%s:%s" % (m.group(1), m.group(2))
            rest = [x.strip() for x in lines[i + 1:i + 40]]
            expr = [x for x in rest if re.match(r"(ASSERT|PANIC|UNREACHABLE)", x)]
            if expr:
                out["assert_expr"] = clean(expr[0])
            frames = [re.sub(r"^#\s*\d+\s+", "", x) for x in rest if re.match(r"#\s*\d+ ", x)]
            out["frames"] = [clean(re.sub(r"\(.*", "", f.replace("(anonymous namespace)", "{anon}")))[:120] for f in frames[:6]]
            break
        msgs = [l.strip() for l in lines if l.strip() and not l.startswith("[")
                and not re.match(r"[\s#]", l) and "Stack trace" not in l]
        if msgs:
            out["messages"] = [clean(x) for x in msgs[-3:]]
        for ext in (".3mf.list", ".gcode.size"):
            if os.path.exists(os.path.join(rdir, label + ext)):
                out["output"] = "3mf written" if ext == ".3mf.list" else open(os.path.join(rdir, label + ext)).read().strip()
        print(json.dumps(out))


if __name__ == "__main__":
    main()
