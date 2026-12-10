#!/usr/bin/env python3
"""Copy a 3MF, removing or replacing volume/object metadata options in Slic3r_PE_model.config.
usage: edit3mf.py in.3mf out.3mf key=value|key=  ...  (key= removes the option; key=value sets it where present)"""
import sys, zipfile, re
src, dst, *edits = sys.argv[1:]
zi = zipfile.ZipFile(src); zo = zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED)
for item in zi.infolist():
    data = zi.read(item.filename)
    if item.filename == 'Metadata/Slic3r_PE_model.config':
        s = data.decode()
        for e in edits:
            k, v = e.split('=', 1)
            pat = r'[ \t]*<metadata type="(volume|object)" key="%s" value="[^"]*"/>\r?\n' % re.escape(k)
            if v == '': s = re.sub(pat, '', s)
            else: s = re.sub(r'(<metadata type="(?:volume|object)" key="%s" value=")[^"]*(")' % re.escape(k), r'\g<1>%s\g<2>' % v, s)
        data = s.encode()
    zo.writestr(item, data)
zo.close()
