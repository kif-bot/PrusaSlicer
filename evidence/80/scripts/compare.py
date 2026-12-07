# Usage: compare.py <a.png> <b.png> [diff.png]: per-channel absolute differences of two RGBA images.
import sys
from PIL import Image, ImageChops
a=Image.open(sys.argv[1]).convert('RGBA'); b=Image.open(sys.argv[2]).convert('RGBA')
assert a.size==b.size, (a.size,b.size)
d=ImageChops.difference(a,b)
px=list(d.getdata()); n=len(px)
mx=max(max(p) for p in px)
mean=sum(sum(p) for p in px)/(4*n)
over=[sum(1 for p in px if max(p)>t)/n*100 for t in (0,8,16,32)]
print(f"{a.size[0]}x{a.size[1]} max={mx} mean={mean:.3f} pixels>0:{over[0]:.2f}% >8:{over[1]:.2f}% >16:{over[2]:.2f}% >32:{over[3]:.2f}%")
if len(sys.argv)>3:
    d=d.convert('RGB').point(lambda v: min(255,v*8)); d.save(sys.argv[3])
