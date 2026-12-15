#!/usr/bin/env python3
"""Stage the #952 fix results for evidence/952/fix/results.

usage: python3 -B ev952fix.py <out952fix dir> <evidence/952/results dir> <dest results dir>

Writes only derived tables (no raw application logs): per test outcome of the base (tests
commit) and fix (fix commit) builds, the ctest summary lines, and the CLI cases next to the
master results of evidence/952.
"""
import json
import os
import re
import shutil
import sys

ANSI = re.compile(r"\x1b\[[0-9;]*m")


def clean(line):
    line = ANSI.sub("", line).rstrip()
    # Keep repository relative paths only.
    line = re.sub(r"/\S*?/(src|tests|bundled_deps)/", r"\1/", line)
    return line


def jsonl(path):
    with open(path) as f:
        return [json.loads(l) for l in f if l.strip()]


def test_table(out, phase):
    names = dict(l.strip().split("|", 1) for l in open(f"{out}/{phase}/tests_index.txt") if l.strip())
    rows = ["label\tname\texit\telapsed_s\tpeak_rss_mb\tfirst_abort_site\tcatch2_summary"]
    for r in jsonl(f"{out}/{phase}/tests.jsonl"):
        log = [clean(l) for l in open(f"{out}/{phase}/{r['label']}.log", errors="replace")]
        site = next((re.search(r"Assertion failed at (\S+:\d+)", l).group(1)
                     for l in log if "Assertion failed at" in l), "-")
        summ = next((l.strip() for l in log if l.startswith("All tests passed")), None)
        if summ is None:
            tc = next((l.strip() for l in log if l.startswith("test cases:")), "")
            asr = next((l.strip() for l in log if l.startswith("assertions:")), "")
            summ = (tc + "; " + asr).strip("; ") or "-"
        summ = re.sub(r"\s+", " ", summ)
        rows.append("\t".join([r["label"], names[r["label"]], str(r["exit"]), str(r["elapsed_s"]),
                               str(r["peak_rss_mb"]), site, summ]))
    return "\n".join(rows) + "\n"


def status(r):
    if r is None:
        return "-"
    if r.get("timed_out"):
        return "timeout"
    if r.get("signal"):
        return f"signal {r['signal']}"
    return f"exit {r['exit']}"


def main():
    out, master, dest = sys.argv[1:4]
    os.makedirs(dest, exist_ok=True)
    for phase in ("base", "fix"):
        with open(f"{dest}/{phase}_tests.tsv", "w") as f:
            f.write(test_table(out, phase))
        shutil.copy(f"{out}/{phase}/files.sha256", f"{dest}/{phase}_files.sha256")
    shutil.copy(f"{out}/fix/launcher.sha256", f"{dest}/launcher.sha256")
    shutil.copy(f"{out}/fix/compiled_units.txt", f"{dest}/compiled_units.txt")
    shutil.copy(f"{out}/build_type.txt", f"{dest}/build_type.txt")
    ct = [clean(l) for l in open(f"{out}/fix/ctest.log", errors="replace")]
    keep = [l for l in ct if re.search(r"Test +#\d+:|tests passed|Total Test time|^\s+\d+ - |ctest exit", l)]
    with open(f"{dest}/ctest_summary.txt", "w") as f:
        f.write("\n".join(keep) + "\n")
    shutil.copy(f"{out}/runs.jsonl", f"{dest}/runs.jsonl")
    shutil.copy(f"{out}/summary.jsonl", f"{dest}/summary.jsonl")

    m = {(r["case"], r["mode"]): r for r in jsonl(f"{master}/summary.jsonl")}
    x = {(r["case"], r["mode"]): r for r in jsonl(f"{out}/summary.jsonl")}
    rows = ["case\tmode\tmaster\tfix\tfix_output\tfix_gcode_body_sha256\tfix_elapsed_s\tfix_peak_rss_mb"]
    for k in sorted(set(m) | set(x)):
        r = x.get(k)
        sha = "-"
        p = f"{out}/runs/{k[0]}.slice.gcode.body.sha256"
        if k[1] == "slice" and os.path.exists(p):
            sha = open(p).read().strip()
        master_s = status(m.get(k))
        if m.get(k) and m[k].get("output"):
            master_s += f" ({m[k]['output']})"
        rows.append("\t".join([k[0], k[1], master_s, status(r), (r or {}).get("output", "-"), sha,
                               str((r or {}).get("elapsed_s", "-")), str((r or {}).get("peak_rss_mb", "-"))]))
    with open(f"{dest}/cli_cases.tsv", "w") as f:
        f.write("\n".join(rows) + "\n")


if __name__ == "__main__":
    main()
