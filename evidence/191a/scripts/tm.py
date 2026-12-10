#!/usr/bin/env python3
"""usage: tm.py <time-file> <log-file> cmd... ; writes 'wall_s maxrss_kb' of the command."""
import sys, subprocess, time, resource
t0 = time.monotonic()
with open(sys.argv[2], 'w') as log: rc = subprocess.call(sys.argv[3:], stdout=log, stderr=subprocess.STDOUT)
wall = time.monotonic() - t0
open(sys.argv[1], 'w').write(f'{wall:.2f} {resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss}\n')
sys.exit(rc)
