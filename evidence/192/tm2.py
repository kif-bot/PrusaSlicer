#!/usr/bin/env python3
"""usage: tm2.py <time-file> <log-file> cmd... ; writes 'wall_s cpu_s maxrss_kb' of the command."""
import sys, subprocess, time, resource
t0 = time.monotonic()
with open(sys.argv[2], 'w') as log: rc = subprocess.call(sys.argv[3:], stdout=log, stderr=subprocess.STDOUT)
wall = time.monotonic() - t0; u = resource.getrusage(resource.RUSAGE_CHILDREN)
open(sys.argv[1], 'w').write(f'{wall:.2f} {u.ru_utime + u.ru_stime:.2f} {u.ru_maxrss}\n')
sys.exit(rc)
