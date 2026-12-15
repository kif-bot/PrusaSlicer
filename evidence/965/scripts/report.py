#!/usr/bin/env python3
"""One JSON line for a run: label, exit code, the files the run wrote (name, size, encoding by the
first 4 bytes: GCDE = binary G-code), the printer_settings_id and printer_model found in a G-code,
and the last messages on the error output that are not log lines. Usage: report.py <label> <exit code> <run dir> <stderr file>"""
import json, os, re, sys

label, code, run_dir, err = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
files = []
for name in sorted(os.listdir(run_dir)):
    p = os.path.join(run_dir, name)
    if not os.path.isfile(p):
        continue
    data = open(p, "rb").read()
    m = re.search(rb"printer_settings_id ?= ?([^\r\n\x00]+)", data)
    # 2.9.7 ASCII: "; printer_model = MK3S"; binary metadata: "printer_model=MK3S"; 3.0 ASCII: JSON.
    pm = re.search(rb'(?:printer_model ?= ?|"printer_model": ")([A-Za-z0-9.+_-]+)', data)
    files.append({
        "name": name,
        "bytes": len(data),
        "encoding": "binary" if data[:4] == b"GCDE" else "ASCII",
        "printer_settings_id": m.group(1).decode(errors="replace").strip() if m else None,
        "printer_model": pm.group(1).decode() if pm else None,
    })
lines = [l for l in open(err, errors="replace").read().splitlines() if l.strip()]
# Messages of the CLI, not its timestamped log lines.
errors = [l for l in lines if not l.startswith("[20")]
print(json.dumps({"label": label, "exit": code, "files": files, "stderr": errors[-3:]}))
