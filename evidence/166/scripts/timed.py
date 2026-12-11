#!/usr/bin/env python3
"""usage: timed.py <time-file> cmd...: run cmd, write '<wall s> <peak RSS kB>' of the child to time-file."""
import sys, subprocess, time, resource
t0 = time.monotonic()
rc = subprocess.call(sys.argv[2:])
wall = time.monotonic() - t0
rss = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
open(sys.argv[1], 'w').write(f'{wall:.2f} {rss}\n')
sys.exit(rc)
