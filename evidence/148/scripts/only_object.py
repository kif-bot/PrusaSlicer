# only_object.py SRC.3mf DST.3mf OBJECT_ID  (keeps one top-level object, its build items and its config)
import sys, zipfile, re
src, dst, keep = sys.argv[1], sys.argv[2], sys.argv[3]
zin = zipfile.ZipFile(src); zout = zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED)
for it in zin.infolist():
    data = zin.read(it.filename)
    if it.filename == '3D/3dmodel.model':
        s = data.decode()
        s = re.sub(r'<object id="(\d+)"[^>]*>.*?</object>\s*', lambda m: m.group(0) if m.group(1) == keep else '', s, flags=re.S)
        s = re.sub(r'<item [^>]*/>\s*', lambda m: m.group(0) if re.search(r'objectid="%s"' % keep, m.group(0)) else '', s)
        data = s.encode()
    elif it.filename == 'Metadata/Slic3r_PE_model.config':
        s = data.decode()
        s = re.sub(r'<object id="(\d+)"[^>]*>.*?</object>\s*', lambda m: m.group(0) if m.group(1) == keep else '', s, flags=re.S)
        data = s.encode()
    zout.writestr(it, data)
zout.close()
