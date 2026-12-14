#!/usr/bin/env python3
"""Run a command, sample its VmSize, VmRSS and thread count every 0.5 s, and keep two copies of
its /proc/<pid>/maps and thread names: 3 s after start and at the largest VmSize seen.

Usage: mapsnap.py <prefix> -- <command...>
Writes <prefix>.ts (seconds, VmSize MB, VmRSS MB, threads), <prefix>.maps.start, <prefix>.maps.peak.
Run it under bounded.py: the address-space limit and the timeout apply to the command too.
"""
import os
import subprocess
import sys
import time


def status(pid):
    out = {}
    with open(f"/proc/{pid}/status") as f:
        for line in f:
            k, _, v = line.partition(":")
            out[k] = v.strip()
    return out


def copy_maps(pid, path):
    with open(f"/proc/{pid}/maps") as src, open(path, "w") as dst:
        dst.write(src.read())


def copy_threads(pid, path):
    names = {}
    for tid in os.listdir(f"/proc/{pid}/task"):
        try:
            with open(f"/proc/{pid}/task/{tid}/comm") as f:
                n = f.read().strip()
        except OSError:
            continue
        n = n.rstrip("0123456789:-_ ") or n
        names[n] = names.get(n, 0) + 1
    with open(path, "w") as f:
        for n, c in sorted(names.items(), key=lambda kv: -kv[1]):
            f.write(f"{c} {n}\n")


def main():
    sep = sys.argv.index("--")
    prefix, cmd = sys.argv[1], sys.argv[sep + 1:]
    proc = subprocess.Popen(cmd)
    t0 = time.time()
    peak, last_snap, started = 0, 0.0, False
    with open(prefix + ".ts", "w") as ts:
        while proc.poll() is None:
            t = time.time() - t0
            try:
                st = status(proc.pid)
                vm = int(st["VmSize"].split()[0]) // 1024
                rss = int(st["VmRSS"].split()[0]) // 1024
                ts.write(f"{t:.1f} {vm} {rss} {st['Threads']}\n")
                ts.flush()
                if not started and t >= 3.0:
                    copy_maps(proc.pid, prefix + ".maps.start")
                    copy_threads(proc.pid, prefix + ".threads.start")
                    started = True
                if vm > peak + 256 and t - last_snap >= 2.0:
                    copy_maps(proc.pid, prefix + ".maps.peak")
                    copy_threads(proc.pid, prefix + ".threads.peak")
                    peak, last_snap = vm, t
            except (OSError, KeyError, ValueError):
                pass
            time.sleep(0.5)
    sys.exit(proc.returncode)


if __name__ == "__main__":
    main()
