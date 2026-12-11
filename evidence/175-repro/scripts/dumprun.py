"""Print the first extrusion run at a layer that passes within 0.05 mm of a point, as (x, y, width) per point.

Usage: python3 -B dumprun.py <gcode> <z as in ;Z:> <x> <y>
Runs are split per ;TYPE and at every travel, as in foldback.py.
"""
import sys, re
path, z0, x0, y0 = sys.argv[1], sys.argv[2], float(sys.argv[3]), float(sys.argv[4])
z=None; role=None; w=None; x=y=0.0; run=[]; runs=[]
for line in open(path):
    if line.startswith(';Z:'):
        z=line[3:].strip()
    elif line.startswith(';TYPE:'):
        if run: runs.append((z,role,run)); run=[]
        role=line[6:].strip()
    elif line.startswith(';WIDTH:'):
        w=float(line[7:])
    elif line.startswith(('G1 ','G0 ')):
        d=dict(re.findall(r'([XYE])([-+]?\d*\.?\d+)', line.split(';')[0]))
        nx,ny=float(d.get('X',x)),float(d.get('Y',y)); e=float(d.get('E',0))
        if line.startswith('G1') and e>0 and (nx,ny)!=(x,y):
            if not run: run=[(x,y,None)]
            run.append((nx,ny,w))
        elif (nx,ny)!=(x,y):
            if run: runs.append((z,role,run)); run=[]
        x,y=nx,ny
for z,role,run in runs:
    if z==z0 and any(abs(px-x0)<0.05 and abs(py-y0)<0.05 for px,py,_ in run):
        i=min(range(len(run)), key=lambda k: abs(run[k][0]-x0)+abs(run[k][1]-y0))
        print(role, len(run), 'points; around', i)
        for k in range(max(0,i-6), min(len(run), i+8)):
            print(k, run[k])
        break
