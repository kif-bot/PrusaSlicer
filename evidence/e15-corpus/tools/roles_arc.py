"""usage: roles_arc.py file.gcode ROLE[,ROLE] [zmin zmax] -> per-layer extruded length (mm) of the roles, G2/G3 arcs by arc length"""
import sys,re,math
g,roles=sys.argv[1],sys.argv[2].split(',')
zmin=float(sys.argv[3]) if len(sys.argv)>3 else -1; zmax=float(sys.argv[4]) if len(sys.argv)>4 else 1e9
z=None;x=y=None;role=None;out={}
for line in open(g,errors='replace'):
    if line.startswith(';Z:'): z=round(float(line[3:]),3); continue
    if line.startswith(';TYPE:'): role=line[6:].strip(); continue
    if not line.startswith(('G0 ','G1 ','G2 ','G3 ')): continue
    m=dict((k,float(v)) for k,v in re.findall(r'([XYEIJ])([-\d.]+)',line.split(';')[0]))
    nx,ny=m.get('X',x),m.get('Y',y)
    if 'E' in m and m['E']>0 and x is not None and role in roles and z is not None and zmin<=z<=zmax:
        if line[1] in '23':
            cx,cy=x+m.get('I',0),y+m.get('J',0); r=math.hypot(x-cx,y-cy)
            d=math.atan2(ny-cy,nx-cx)-math.atan2(y-cy,x-cx)
            if line[1]=='2': d=-d
            d%=2*math.pi; L=r*(d if d>0 else 2*math.pi)
        else: L=math.hypot(nx-x,ny-y)
        out.setdefault(z,{}).setdefault(role,0.); out[z][role]+=L
    x,y=nx,ny
for z in sorted(out):
    print(f"z {z:8.3f} "+"  ".join(f"{r}: {v:7.1f}" for r,v in sorted(out[z].items())))
