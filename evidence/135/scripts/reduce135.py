import sys, re, zipfile, csv, io
src, dst, keep = sys.argv[1], sys.argv[2], int(sys.argv[3])
zin = zipfile.ZipFile(src); zout = zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED)
changed = []
for it in zin.infolist():
    data = zin.read(it.filename)
    if it.filename == 'Metadata/Slic3r_PE.config':
        out = []
        for line in data.decode().split('\n'):
            m = re.match(r'^; (\w+) = (.*)$', line)
            if m:
                k, v = m.group(1), m.group(2)
                for sep in (';', ','):
                    if sep == ';' and v.count(';') == 17:
                        items = next(csv.reader([v], delimiter=';', quotechar='"'))
                    elif sep == ',' and v.count(',') == 17:
                        items = v.split(',')
                    else:
                        continue
                    if len(items) == 18:
                        v = items[keep]; changed.append(k); break
                if k in ('wipe_tower', 'single_extruder_multi_material'): v = '0'
                line = f'; {k} = {v}'
            out.append(line)
        data = '\n'.join(out).encode()
    elif it.filename == 'Metadata/Slic3r_PE_model.config':
        data = data.replace(b'key="extruder" value="3"', b'key="extruder" value="1"')
    zout.writestr(it, data)
zout.close(); print(len(changed), 'reduced:', ' '.join(changed))
