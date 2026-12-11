import json, sys, zipfile
src, outdir = sys.argv[1], sys.argv[2]
zin = zipfile.ZipFile(src)
base = json.loads(zin.read('Metadata/PrusaSlicer3_project.json'))
print('object_settings keys:', sorted(base['objects'][0]['object_settings'].keys()))
def write(name, mutate):
    d = json.loads(json.dumps(base))
    mutate(d)
    with zipfile.ZipFile(f'{outdir}/{name}.3mf', 'w', zipfile.ZIP_DEFLATED) as zout:
        for i in zin.infolist():
            data = zin.read(i.filename)
            if i.filename == 'Metadata/PrusaSlicer3_project.json':
                data = json.dumps(d).encode()
            zout.writestr(zipfile.ZipInfo(i.filename, i.date_time), data, compress_type=zipfile.ZIP_DEFLATED)
def tool(v):
    def m(d):
        for e in d['config_containers'][0]['configuration']['toolprint_settings']['fill_density']:
            e['value'] = v
    return m
def no_override(d):
    del d['objects'][0]['object_settings']['fill_density']
write('A-as-is', lambda d: None)
write('B-tool-50', tool(50.0))
write('C-no-object-override', no_override)
write('D-no-object-override-tool-50', lambda d: (no_override(d), tool(50.0)(d)))
