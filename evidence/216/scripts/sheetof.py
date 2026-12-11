import glob, json, os, sys
for f in sorted(glob.glob(os.path.join(sys.argv[1], 'physical_printer', '*.json'))):
    sheet = (json.load(open(f)).get('hw_config') or {}).get('sheet', {})
    print('stored sheet:', sheet.get('id'), '/', sheet.get('name'))
