import sys, zipfile, re, struct
z = zipfile.ZipFile(sys.argv[1]); xml = z.read('3D/3dmodel.model').decode()
out = open(sys.argv[2], 'w'); out.write('solid m\n')
for obj in re.findall(r'<object[^>]*>(.*?)</object>', xml, re.S):
    v = [tuple(map(float, m)) for m in re.findall(r'<vertex x="([^"]+)" y="([^"]+)" z="([^"]+)"', obj)]
    for a,b,c in re.findall(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"', obj):
        out.write(' facet normal 0 0 0\n  outer loop\n')
        for i in (a,b,c): out.write('   vertex %g %g %g\n' % v[int(i)])
        out.write('  endloop\n endfacet\n')
out.write('endsolid m\n')
