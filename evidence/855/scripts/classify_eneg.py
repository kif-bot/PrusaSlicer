#!/usr/bin/env python3
"""Classify the changed G1 lines between two G-code files with the same line count: the XY of the move
is the same and only the Z word and/or E changes. Prints counts and the largest E changes."""
import re, sys
def words(l):
    return dict((w[0], w[1:]) for w in l.split(';')[0].split()[1:])
a = open(sys.argv[1]).read().split('\n'); b = open(sys.argv[2]).read().split('\n')
if len(a) != len(b):
    print('line counts differ', len(a), len(b)); sys.exit()
kinds = {}; biggest = []
for i, (x, y) in enumerate(zip(a, b)):
    if x == y or not x.startswith('G1'):
        if x != y: kinds['other'] = kinds.get('other', 0) + 1
        continue
    wa, wb = words(x), words(y)
    if wa.get('X') != wb.get('X') or wa.get('Y') != wb.get('Y'):
        kinds['XY changed'] = kinds.get('XY changed', 0) + 1; continue
    k = ('Z dropped' if 'Z' in wa and 'Z' not in wb else 'Z changed' if wa.get('Z') != wb.get('Z') else 'Z same') + \
        (', E changed' if wa.get('E') != wb.get('E') else '')
    kinds[k] = kinds.get(k, 0) + 1
    if 'E' in wa and 'E' in wb:
        biggest.append((abs(float(wb['E']) - float(wa['E'])), i + 1, x, y))
print(sys.argv[2].split('/')[-1], kinds)
for d, i, x, y in sorted(biggest, reverse=True)[:2]:
    print('   line %d: %s  ->  %s' % (i, x, y))
