"""Prepares copies of the #348 reporter projects for PrusaSlicer 3.0.
usage: python3 -B prep3mf.py <in.3mf> <out.3mf> [--instances N] [--mk4]
 --instances N : keep only the first N build items (instances)
 --text        : set binary_gcode = 0 (for PrusaSlicer 2.9.7 reference runs, otherwise untouched)
 --mk4         : replace the printer of the project (a non-Prusa printer cannot be loaded by 3.0) by the
                 Prusa MK4 0.4 and nothing else (print settings of the project stay)."""
import re, sys, zipfile

src, dst = sys.argv[1], sys.argv[2]
n = int(sys.argv[sys.argv.index('--instances') + 1]) if '--instances' in sys.argv else None
mk4 = '--mk4' in sys.argv
text = '--text' in sys.argv
zin = zipfile.ZipFile(src)
zout = zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED)
for it in zin.infolist():
    data = zin.read(it.filename)
    if it.filename == '3D/3dmodel.model' and n:
        t = data.decode()
        items = re.findall(r'<item [^>]*/>', t)
        for extra in items[n:]:
            t = t.replace(extra, '')
        # drop the objects only referenced by removed items
        data = t.encode()
    if it.filename == 'Metadata/Slic3r_PE_model.config' and n:
        t = data.decode()
        t = re.sub(r'instances_count="\d+"', 'instances_count="%d"' % n, t)
        data = t.encode()
    if it.filename == 'Metadata/Slic3r_PE.config' and (mk4 or text):
        t = data.decode()
        def setk(k, v):
            global t
            if re.search(r'^; %s = .*$' % k, t, re.M):
                t = re.sub(r'^; %s = .*$' % k, '; %s = %s' % (k, v), t, flags=re.M)
            else:
                t += '; %s = %s\n' % (k, v)
        if text:
            setk('binary_gcode', '0')
        if not mk4:
            data = t.encode(); zout.writestr(it, data); continue
        setk('printer_model', 'MK4')
        setk('printer_variant', '0.4')
        setk('printer_vendor', 'PrusaResearch')
        setk('printer_settings_id', 'Original Prusa MK4 Input Shaper 0.4 nozzle')
        setk('bed_shape', '0x0,250x0,250x210,0x210')
        data = t.encode()
    zout.writestr(it, data)
zout.close()
