"""Makes a 0.6 mm nozzle copy of the reporter's project of prusa3d/PrusaSlicer#15069 (Prusa MINI, the 3.0 CLI
installs only 0.4 printer profiles): nozzle_diameter 0.6 and all extrusion widths x 1.5. With --triangle DEG the
wedge mesh is replaced by an isosceles triangle prism (apex angle DEG, 30 mm legs, 5 mm high) with the same
vertex/triangle topology.  usage: python3 -B mk06.py <in.3mf> <out.3mf> [--triangle DEG]"""
import math, re, sys, zipfile

WIDTHS = {'nozzle_diameter': '0.6', 'printer_variant': '0.6', 'external_perimeter_extrusion_width': '0.68',
          'extrusion_width': '0.68', 'first_layer_extrusion_width': '0.75', 'infill_extrusion_width': '0.68',
          'perimeter_extrusion_width': '0.68', 'solid_infill_extrusion_width': '0.68',
          'top_infill_extrusion_width': '0.63', 'support_material_extrusion_width': '0.6'}

def triangle_model(src, deg):
    a = math.radians(deg) / 2; L = 30.0; cx = 2 * L * math.cos(a) / 3
    A, B, C = (-cx, 0), (L * math.cos(a) - cx, L * math.sin(a)), (L * math.cos(a) - cx, -L * math.sin(a))
    vs = [(A, -2.5), (B, -2.5), (C, -2.5), (C, 2.5), (B, 2.5), (A, 2.5)]   # same order as the wedge's vertices
    vx = '\n'.join('     <vertex x="%.6f" y="%.6f" z="%.6f"/>' % (p[0], p[1], z) for p, z in vs)
    src = re.sub(r'<vertices>.*?</vertices>', '<vertices>\n' + vx + '\n    </vertices>', src, flags=re.S)
    return src.replace(' 91.7677692 88.2322277 12.5"', ' 90 90 2.5"')

src, dst = sys.argv[1], sys.argv[2]
deg = int(sys.argv[4]) if len(sys.argv) > 4 and sys.argv[3] == '--triangle' else None
with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
        data = zin.read(item.filename)
        if item.filename == 'Metadata/Slic3r_PE.config':
            s = data.decode()
            for k, v in WIDTHS.items():
                s, n = re.subn(r'^; %s = .*$' % k, '; %s = %s' % (k, v), s, flags=re.M)
                assert n == 1, k
            data = s.encode()
        elif item.filename == '3D/3dmodel.model' and deg is not None:
            data = triangle_model(data.decode(), deg).encode()
        zout.writestr(item.filename, data)
