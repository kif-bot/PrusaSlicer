# Measuring script for #249/#250 with a newer OCCT (OCP wheel): the meshing of OCCTWrapper.cpp.
import sys, time
from OCP.STEPControl import STEPControl_Reader
from OCP.BRepMesh import BRepMesh_IncrementalMesh
from OCP.TopExp import TopExp_Explorer
from OCP.TopAbs import TopAbs_FACE, TopAbs_REVERSED
from OCP.TopoDS import TopoDS
from OCP.BRep import BRep_Tool
from OCP.TopLoc import TopLoc_Location
from OCP.ShapeFix import ShapeFix_Shape
from OCP.BRepBuilderAPI import BRepBuilderAPI_Transform
from OCP.gp import gp_Trsf

def solids(path):
    # The whole file as one shape (the wrapper meshes it solid by solid; the faces are the same).
    r = STEPControl_Reader()
    assert int(r.ReadFile(path)) == 1
    r.TransferRoots()
    return [r.OneShape()]

def count(shape):
    faces = failed = 0; ids = {}; edges = {}
    ex = TopExp_Explorer(shape, TopAbs_FACE)
    while ex.More():
        face = (getattr(TopoDS, "Face_s", None) or TopoDS.Face)(ex.Current()); faces += 1
        loc = TopLoc_Location(); t = (getattr(BRep_Tool, "Triangulation_s", None) or BRep_Tool.Triangulation)(face, loc)
        if t is None:
            failed += 1; ex.Next(); continue
        trsf = loc.Transformation(); nid = [0]
        for i in range(1, t.NbNodes() + 1):
            p = t.Node(i).Transformed(trsf)
            k = (round(p.X(), 5), round(p.Y(), 5), round(p.Z(), 5))
            nid.append(ids.setdefault(k, len(ids)))
        for i in range(1, t.NbTriangles() + 1):
            a, b, c = t.Triangle(i).Get()
            v = (nid[a], nid[b], nid[c])
            if len(set(v)) < 3: continue
            for e in range(3):
                x, y = sorted((v[e], v[(e + 1) % 3])); edges[(x, y)] = edges.get((x, y), 0) + 1
        ex.Next()
    return faces, failed, sum(1 for n in edges.values() if n == 1)

for path in sys.argv[1:]:
    for fix in (False, True, "copy"):
        for lin, ang in ((0.005, 1.0), (0.003, 0.5)):
            tot = [0, 0, 0]; t0 = time.time()
            for s in solids(path):
                if fix == "copy":
                    # as OCCTWrapper.cpp: BRepBuilderAPI_Transform with copy of the geometry
                    s = BRepBuilderAPI_Transform(s, gp_Trsf(), True).Shape()
                elif fix:
                    sf = ShapeFix_Shape(s); sf.Perform(); s = sf.Shape()
                BRepMesh_IncrementalMesh(s, lin, False, ang, True)
                tot = [a + b for a, b in zip(tot, count(s))]
            print(f"{path.split('/')[-1]}: {'transform copy (as the wrapper)' if fix == 'copy' else 'ShapeFix_Shape' if fix else 'plain reader'} ({lin} mm, {ang} rad): faces {tot[0]} failed {tot[1]} open_edges {tot[2]} time {time.time()-t0:.2f}s", flush=True)
