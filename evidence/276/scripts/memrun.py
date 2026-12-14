#!/usr/bin/env python3
"""Run a command and record its memory: the peak resident set of the process tree sampled every 0.2 s (/proc),
the kernel's maximum resident set of the waited child (getrusage) and the wall time.

Usage: python3 -B memrun.py <out.mem> <timeout s> [--kill-above KB] [--gdb] [--stack "<cmd>" [--stack-after S1,S2]]
       -- <command>...
Writes `<out.mem>`: rc, wall s, maxrss_kb (getrusage), peak_tree_kb (sampled), killed_above (0/1), then the samples
`t rss_kb`, one per second (also written while the command runs, to `<out.mem>.samples`). With --kill-above the command
is killed when the tree's resident set exceeds KB; with --gdb, the stacks of all its threads are written first to
`<out.mem>.bt` (gdb -batch). --stack runs `<cmd> -p <pid>` (e.g. eu-stack) at the kill and after the given
seconds, into `<out.mem>.stack-<when>`.
"""
import ctypes
import os
import resource
import subprocess
import sys
import time


def tree_rss(pid):
    kids, total = [pid], 0
    seen = set()
    while kids:
        p = kids.pop()
        if p in seen:
            continue
        seen.add(p)
        try:
            with open(f"/proc/{p}/status") as f:
                for line in f:
                    if line.startswith("VmRSS:"):
                        total += int(line.split()[1])
            with open(f"/proc/{p}/task/{p}/children") as f:
                kids += [int(x) for x in f.read().split()]
        except OSError:
            pass
    return total


def main():
    out, timeout = sys.argv[1], float(sys.argv[2])
    opts = sys.argv[3:sys.argv.index("--")]
    kill_above = int(opts[opts.index("--kill-above") + 1]) if "--kill-above" in opts else 0
    use_gdb = "--gdb" in opts
    stack_cmd = opts[opts.index("--stack") + 1].split() if "--stack" in opts else None
    stack_after = [float(x) for x in opts[opts.index("--stack-after") + 1].split(",")] if "--stack-after" in opts else []
    cmd = sys.argv[sys.argv.index("--") + 1:]
    live = open(out + ".samples", "w", buffering=1)
    killed = 0
    start = time.time()
    def allow_trace():
        # Let a stack sampler that is not an ancestor attach (Yama ptrace_scope 1): PR_SET_PTRACER_ANY.
        ctypes.CDLL(None).prctl(0x59616D61, ctypes.c_ulong(-1), 0, 0, 0)

    def stack(tag):
        if not stack_cmd:
            return
        try:
            with open(f"{out}.stack-{tag}", "w") as f:
                subprocess.run(stack_cmd + ["-p", str(proc.pid)], stdout=f, stderr=subprocess.STDOUT, timeout=120)
        except Exception as e:  # noqa: BLE001
            live.write(f"stack failed: {e}\n")

    proc = subprocess.Popen(cmd, stdout=sys.stdout, stderr=sys.stderr, preexec_fn=allow_trace)
    peak, samples, last = 0, [], -1
    rc = None
    while rc is None:
        rss = tree_rss(proc.pid)
        peak = max(peak, rss)
        t = time.time() - start
        if int(t) != last:
            samples.append((int(t), rss))
            live.write(f"{int(t)} {rss}\n")
            last = int(t)
        if stack_after and t > stack_after[0]:
            stack(f"t{stack_after.pop(0):g}")
        if kill_above and rss > kill_above and not killed:
            killed = 1
            live.write(f"{t:.1f} {rss} kill\n")
            stack("kill")
            if use_gdb:
                try:
                    with open(out + ".bt", "w") as bt:
                        subprocess.run(["gdb", "-batch", "-p", str(proc.pid), "-ex", "info threads", "-ex",
                                        "thread apply all bt 25"], stdout=bt, stderr=subprocess.STDOUT, timeout=300)
                except Exception as e:  # noqa: BLE001
                    live.write(f"gdb failed: {e}\n")
            proc.kill()
        if t > timeout:
            proc.kill()
        time.sleep(0.2)
        rc = proc.poll()
    wall = time.time() - start
    maxrss = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    with open(out, "w") as f:
        f.write(f"rc {rc}\nwall_s {wall:.1f}\nmaxrss_kb {maxrss}\npeak_tree_kb {peak}\nkilled_above {killed}\n")
        f.writelines(f"{t} {r}\n" for t, r in samples)
    sys.exit(rc)


if __name__ == "__main__":
    main()
