#!/usr/bin/env python3
"""Run one command, sample its memory and threads, and timestamp its log lines.

Usage: probe.py <prefix> <timeout_s> <as_limit_gib> -- <command...>

The command runs with RLIMIT_AS = <as_limit_gib> (the address-space limit that #284 hits) in its
own process group, and is killed after <timeout_s>. Every 0.2 s the probe reads
/proc/<pid>/status and /proc/<pid>/maps, and every 0.5 s the thread names. It writes:
- <prefix>.ts: one JSON object per sample: t (s), vm, rss, hwm (MiB), threads, arenas (glibc
  malloc arena heaps: anonymous 64 MiB-aligned blocks of 64 MiB), names ({name: count}, when read);
- <prefix>.log: the merged stdout and stderr, each line prefixed with "<t> ";
- <prefix>.json: exit code, wall time, timeout, peak VmSize, RSS and VmHWM, peak threads, bad_alloc.
Standard library only. Thread names are folded: trailing digits and separators are dropped
("llvmpipe-12" -> "llvmpipe", "slic3r_tbb_3" -> "slic3r_tbb").
"""
import json
import os
import resource
import signal
import subprocess
import sys
import threading
import time

MIB = 1 << 20
ARENA = 64 * MIB


def status(pid):
    out = {}
    with open(f"/proc/{pid}/status") as f:
        for line in f:
            k, _, v = line.partition(":")
            out[k] = v.strip()
    return out


def arena_heaps(pid):
    """Count the glibc arena heaps: an rw block at a 64 MiB boundary, followed by its PROT_NONE
    reserve, 64 MiB together (or a fully reserved 64 MiB block)."""
    rows = []
    with open(f"/proc/{pid}/maps") as f:
        for line in f:
            parts = line.split(None, 5)
            lo, hi = (int(x, 16) for x in parts[0].split("-"))
            rows.append((lo, hi, parts[1], parts[5].strip() if len(parts) > 5 else ""))
    n, i = 0, 0
    while i < len(rows):
        lo, hi, perm, name = rows[i]
        if name == "" and lo % ARENA == 0:
            end, j = hi, i + 1
            while j < len(rows) and rows[j][3] == "" and rows[j][0] == end and rows[j][1] - lo <= ARENA:
                end = rows[j][1]
                j += 1
            if end - lo == ARENA:
                n += 1
                i = j
                continue
        i += 1
    return n


def thread_names(pid):
    names = {}
    for tid in os.listdir(f"/proc/{pid}/task"):
        try:
            with open(f"/proc/{pid}/task/{tid}/comm") as f:
                n = f.read().strip()
        except OSError:
            continue
        n = n.rstrip("0123456789:-_ ") or n
        names[n] = names.get(n, 0) + 1
    return names


def main():
    sep = sys.argv.index("--")
    prefix, timeout_s, as_gib = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
    cmd = sys.argv[sep + 1:]
    limit = int(as_gib * (1 << 30))

    def pre():
        os.setsid()
        resource.setrlimit(resource.RLIMIT_AS, (limit, limit))

    t0 = time.monotonic()
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, preexec_fn=pre)
    log = open(prefix + ".log", "w")
    text = []

    def reader():
        for raw in proc.stdout:
            line = raw.decode("utf-8", "replace").rstrip("\n")
            log.write(f"{time.monotonic() - t0:.2f} {line}\n")
            log.flush()
            text.append(line)

    rt = threading.Thread(target=reader, daemon=True)
    rt.start()
    peak = {"vm": 0, "rss": 0, "hwm": 0, "threads": 0, "arenas": 0}
    timed_out = False
    last_names = -1.0
    with open(prefix + ".ts", "w") as ts:
        while proc.poll() is None:
            t = time.monotonic() - t0
            if t > timeout_s:
                timed_out = True
                os.killpg(proc.pid, signal.SIGTERM)
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    os.killpg(proc.pid, signal.SIGKILL)
                break
            try:
                st = status(proc.pid)
                rec = {
                    "t": round(t, 2),
                    "vm": int(st["VmSize"].split()[0]) // 1024,
                    "rss": int(st["VmRSS"].split()[0]) // 1024,
                    "hwm": int(st["VmHWM"].split()[0]) // 1024,
                    "threads": int(st["Threads"]),
                    "arenas": arena_heaps(proc.pid),
                }
                if t - last_names >= 0.5:
                    rec["names"] = thread_names(proc.pid)
                    last_names = t
                for k in peak:
                    peak[k] = max(peak[k], rec[k])
                ts.write(json.dumps(rec) + "\n")
                ts.flush()
            except (OSError, KeyError, ValueError):
                pass
            time.sleep(0.2)
    proc.wait()
    rt.join(timeout=5)
    log.close()
    joined = "\n".join(text)
    out = {
        "label": os.path.basename(prefix),
        "exit": proc.returncode,
        "timed_out": timed_out,
        "wall_s": round(time.monotonic() - t0, 2),
        "as_limit_gib": as_gib,
        "peak_vm_mib": peak["vm"],
        "peak_rss_mib": peak["rss"],
        "peak_hwm_mib": peak["hwm"],
        "peak_threads": peak["threads"],
        "peak_arenas": peak["arenas"],
        "bad_alloc": "bad_alloc" in joined or "bad allocation" in joined,
    }
    with open(prefix + ".json", "w") as f:
        f.write(json.dumps(out) + "\n")
    print(json.dumps(out), flush=True)


if __name__ == "__main__":
    main()
