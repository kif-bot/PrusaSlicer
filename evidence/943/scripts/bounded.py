#!/usr/bin/env python3
"""Run one command with a wall-clock limit and a coarse address-space safety net, and
report elapsed time, peak RSS and the outcome as one JSON line (standard library only).

Usage: bounded.py <label> <timeout_s> <as_limit_gb> <log file> -- <cmd...>
The real memory limit is the job's cgroup ceiling; RLIMIT_AS (prlimit --as) is set well
above it. The command runs under /usr/bin/time -v when available, and peak RSS is its
"Maximum resident set size" (else ru_maxrss of the child). On timeout the whole process
group gets SIGTERM, then SIGKILL after 10 s. A run that fails at the address-space cap
without a high RSS is reported as inconclusive, not as a reproduction.
With BOUNDED_SAMPLE=<file> set, VmRSS and VmSize of the started process are sampled every
second into <file> (elapsed s, RSS MB, VM MB), to place the peak against the log.
"""
import json, os, resource, signal, subprocess, sys, time

def tree(pid):
    """pid and all its descendants (from /proc/<pid>/task/*/children)."""
    out, todo = [], [pid]
    while todo:
        q = todo.pop()
        out.append(q)
        try:
            for t in os.listdir(f"/proc/{q}/task"):
                todo += [int(c) for c in open(f"/proc/{q}/task/{t}/children").read().split()]
        except OSError:
            pass
    return out


def main():
    label, timeout_s, as_gb, log = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
    cmd = sys.argv[sys.argv.index("--") + 1:]
    limit = int(as_gb * 1024 ** 3)

    def pre():
        os.setsid()
        resource.setrlimit(resource.RLIMIT_AS, (limit, limit))

    tfile = log + ".time"
    if os.path.exists("/usr/bin/time"):
        cmd = ["/usr/bin/time", "-v", "-o", tfile] + cmd
    t0 = time.monotonic()
    with open(log, "wb") as f:
        p = subprocess.Popen(cmd, stdout=f, stderr=subprocess.STDOUT, preexec_fn=pre)
        timed_out = False
        sample = os.environ.get("BOUNDED_SAMPLE")
        try:
            if sample:
                with open(sample, "w") as sf:
                    while p.poll() is None:
                        if time.monotonic() - t0 > timeout_s:
                            raise subprocess.TimeoutExpired(cmd, timeout_s)
                        rss = vm = 0
                        for pid in tree(p.pid):
                            try:
                                st = dict(l.split(":", 1) for l in open(f"/proc/{pid}/status") if ":" in l)
                                rss += int(st["VmRSS"].split()[0]); vm += int(st["VmSize"].split()[0])
                            except (OSError, KeyError, ValueError):
                                pass
                        sf.write("%.1f %.0f %.0f\n" % (time.monotonic() - t0, rss / 1024, vm / 1024))
                        sf.flush()
                        time.sleep(1)
            else:
                p.wait(timeout=timeout_s)
        except subprocess.TimeoutExpired:
            timed_out = True
            os.killpg(p.pid, signal.SIGTERM)
            try:
                p.wait(timeout=10)
            except subprocess.TimeoutExpired:
                os.killpg(p.pid, signal.SIGKILL)
                p.wait()
    elapsed = time.monotonic() - t0
    ru = resource.getrusage(resource.RUSAGE_CHILDREN)
    text = open(log, "rb").read().decode("utf-8", "replace")
    rss_kb, source = ru.ru_maxrss, "rusage"
    if os.path.exists(tfile):
        for line in open(tfile, errors="replace"):
            if "Maximum resident set size" in line:
                rss_kb, source = int(line.rsplit(":", 1)[1]), "time -v"
    rec = {"label": label, "exit": p.returncode, "timed_out": timed_out, "elapsed_s": round(elapsed, 2),
           "peak_rss_mb": round(rss_kb / 1024, 1), "rss_source": source, "as_limit_gb": as_gb, "timeout_s": timeout_s,
           "bad_alloc": ("bad_alloc" in text or "bad allocation" in text or "std::bad_alloc" in text)}
    print(json.dumps(rec), flush=True)
    sys.exit(0)

if __name__ == "__main__":
    main()
