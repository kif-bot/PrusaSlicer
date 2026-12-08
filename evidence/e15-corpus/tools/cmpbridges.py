#!/usr/bin/env python3
"""Compare the bridge directions per layer of two G-code files; print layers whose dominant direction differs."""
import sys
from bridges import analyse
def dom(c):
    tot=sum(c.values()); a,l=c.most_common(1)[0]; return a, l/tot, tot
def diffang(a,b):
    d=abs(a-b)%180; return min(d,180-d)
def tv(x,y):
    bx={};by={}
    for k,v in x.items(): bx[(k+5)//10%18]=bx.get((k+5)//10%18,0)+v
    for k,v in y.items(): by[(k+5)//10%18]=by.get((k+5)//10%18,0)+v
    sx,sy=sum(bx.values()),sum(by.values())
    return 0.5*sum(abs(bx.get(i,0)/sx-by.get(i,0)/sy) for i in range(18))
a,b=analyse(sys.argv[1]),analyse(sys.argv[2])
changed=0
for z in sorted(set(a)|set(b)):
    if z not in a or z not in b: print(f'z={z:.2f} only in {"base" if z in a else "head"}'); changed+=1; continue
    da,db=dom(a[z]),dom(b[z])
    if diffang(da[0],db[0])>10 or tv(a[z],b[z])>0.25: print(f'z={z:.2f} base {da[0]}deg ({da[1]:.0%} of {da[2]:.0f}) -> head {db[0]}deg ({db[1]:.0%} of {db[2]:.0f}) tv={tv(a[z],b[z]):.2f}'); changed+=1
print(f'layers with bridges: base {len(a)}, head {len(b)}, changed {changed}')
