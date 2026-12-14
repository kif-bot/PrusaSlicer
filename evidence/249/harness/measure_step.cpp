// Measuring harness for fork issues #249 and #250 (not part of the application).
// For every solid of a STEP file it counts the faces that BRepMesh leaves without a
// triangulation (the faces OCCTWrapper.cpp skips) and the open edges of the resulting
// mesh, for the meshing of OCCTWrapper.cpp and for variants with shape healing and with
// a retry of the failed faces.
#include <STEPCAFControl_Reader.hxx>
#include <STEPControl_Reader.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFApp_Application.hxx>
#include <TDocStd_Document.hxx>
#include <TDataStd_Name.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopExp_Explorer.hxx>
#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeFix_Wireframe.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <ShapeAnalysis_Surface.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <Poly_Triangulation.hxx>
#include <IMeshTools_Parameters.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <ShapeAnalysis_Wire.hxx>
#include <ShapeExtend_WireData.hxx>
#include <ShapeFix_Face.hxx>
#include <ShapeBuild_ReShape.hxx>
#include <ShapeFix_ShapeTolerance.hxx>
#include <ShapeFix_Edge.hxx>
#include <ShapeFix_Face.hxx>
#include <ShapeFix_Wire.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopExp.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Edge.hxx>
#include <cstdlib>
#include <set>
#include <sstream>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {

struct NamedSolid
{
    TopoDS_Shape solid;
    std::string name;
};

// The same traversal as getNamedSolids() in OCCTWrapper.cpp.
void named_solids(const TopLoc_Location& location, const Handle(XCAFDoc_ShapeTool)& tool, const TDF_Label& label,
                  std::vector<NamedSolid>& out)
{
    TDF_Label referred{label};
    if (tool->IsReference(label))
        tool->GetReferredShape(label, referred);
    std::string name;
    Handle(TDataStd_Name) shape_name;
    if (referred.FindAttribute(TDataStd_Name::GetID(), shape_name))
        name = TCollection_AsciiString(shape_name->Get()).ToCString();
    TopLoc_Location local = location * tool->GetLocation(label);
    TDF_LabelSequence components;
    if (tool->GetComponents(referred, components)) {
        for (Standard_Integer i = 1; i <= components.Length(); ++i)
            named_solids(local, tool, components.Value(i), out);
        return;
    }
    TopoDS_Shape shape;
    tool->GetShape(referred, shape);
    const TopAbs_ShapeEnum type = shape.ShapeType();
    if (type != TopAbs_COMPOUND && type != TopAbs_COMPSOLID && type != TopAbs_SOLID)
        return;
    BRepBuilderAPI_Transform transform(shape, local, Standard_True);
    out.push_back({transform.Shape(), name});
}

struct Params
{
    double linear;
    double angular;
    bool relative;
};

const std::vector<Params> RETRIES{
    {0.001, 0.1, false}, // finer, absolute
    {0.01, 0.5, true},   // relative to the size of the face
    {0.1, 0.5, true},    // coarse relative
};

struct Count
{
    int faces = 0;
    int failed = 0;        // null triangulation, skipped by OCCTWrapper.cpp
    int empty = 0;         // triangulation without triangles
    long triangles = 0;
    long open_edges = 0;   // edges of the mesh used by one triangle only
    long flipped_edges = 0; // edges whose two triangles run the same way (inconsistent orientation)
    double volume = 0.;    // signed volume of the triangles, negative when the mesh is inside out
    double seconds = 0.;
    std::map<std::string, int> failed_types;
};

const char* surface_type(const TopoDS_Face& face)
{
    switch (BRepAdaptor_Surface(face, Standard_False).GetType()) {
    case GeomAbs_Plane: return "plane";
    case GeomAbs_Cylinder: return "cylinder";
    case GeomAbs_Cone: return "cone";
    case GeomAbs_Sphere: return "sphere";
    case GeomAbs_Torus: return "torus";
    case GeomAbs_BezierSurface: return "bezier";
    case GeomAbs_BSplineSurface: return "bspline";
    case GeomAbs_SurfaceOfRevolution: return "revolution";
    case GeomAbs_SurfaceOfExtrusion: return "extrusion";
    case GeomAbs_OffsetSurface: return "offset";
    default: return "other";
    }
}

void mesh(const TopoDS_Shape& shape, const Params& p)
{
    BRepMesh_IncrementalMesh m(shape, p.linear, p.relative, p.angular, true);
}

void mesh_with(const TopoDS_Shape& shape, const Params& p, bool control_surface_deflection, bool internal_vertices)
{
    IMeshTools_Parameters params;
    params.Deflection               = p.linear;
    params.Angle                    = p.angular;
    params.Relative                 = p.relative;
    params.InParallel               = Standard_True;
    params.ControlSurfaceDeflection = control_surface_deflection;
    params.InternalVerticesMode     = internal_vertices;
    BRepMesh_IncrementalMesh m(shape, params);
}

// Counts the faces and the open edges as OCCTWrapper.cpp would build the mesh: vertices of
// the faces are copied and matched by their exact coordinates (as admesh does).
Count count(const TopoDS_Shape& shape)
{
    Count c;
    using Key = std::array<float, 3>;
    std::map<Key, int> ids;
    std::map<std::pair<int, int>, int> edges;
    std::map<std::pair<int, int>, int> directed;
    std::map<int, gp_Pnt> points;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face face = TopoDS::Face(ex.Current());
        ++c.faces;
        TopLoc_Location loc;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(face, loc);
        if (t.IsNull()) {
            ++c.failed;
            ++c.failed_types[surface_type(face)];
            continue;
        }
        if (t->NbTriangles() == 0) {
            ++c.empty;
            continue;
        }
        const gp_Trsf trsf = loc.Transformation();
        std::vector<int> node_ids(t->NbNodes() + 1);
        for (Standard_Integer i = 1; i <= t->NbNodes(); ++i) {
            gp_Pnt p = t->Node(i);
            p.Transform(trsf);
            const Key k{float(p.X()), float(p.Y()), float(p.Z())};
            node_ids[i] = ids.emplace(k, int(ids.size())).first->second;
            points[node_ids[i]] = p;
        }
        for (Standard_Integer i = 1; i <= t->NbTriangles(); ++i) {
            Standard_Integer a, b, d;
            t->Triangle(i).Get(a, b, d);
            if (face.Orientation() == TopAbs_REVERSED)
                std::swap(b, d); // as OCCTWrapper.cpp
            const int v[3]{node_ids[a], node_ids[b], node_ids[d]};
            if (v[0] == v[1] || v[1] == v[2] || v[0] == v[2])
                continue; // degenerate, removed by admesh as well
            ++c.triangles;
            const gp_Pnt &p0 = points[v[0]], &p1 = points[v[1]], &p2 = points[v[2]];
            c.volume += gp_Vec(p0.XYZ()).Dot(gp_Vec(p1.XYZ()).Crossed(gp_Vec(p2.XYZ()))) / 6.;
            for (int e = 0; e < 3; ++e) {
                ++directed[{v[e], v[(e + 1) % 3]}];
                int x = v[e], y = v[(e + 1) % 3];
                if (x > y)
                    std::swap(x, y);
                ++edges[{x, y}];
            }
        }
    }
    for (const auto& [edge, n] : edges) {
        if (n == 1)
            ++c.open_edges;
        else if (n == 2 && (directed[edge] == 2 || directed[{edge.second, edge.first}] == 2))
            ++c.flipped_edges;
    }
    return c;
}

// Meshes again each face which has no triangulation, alone, with the parameters.
void retry_failed(const TopoDS_Shape& shape, const std::vector<Params>& attempts)
{
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face face = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        for (const Params& p : attempts) {
            if (!BRep_Tool::Triangulation(face, loc).IsNull())
                break;
            BRepMesh_IncrementalMesh m(face, p.linear, p.relative, p.angular, false);
        }
    }
}

TopoDS_Shape shape_fix(const TopoDS_Shape& shape)
{
    Handle(ShapeFix_Shape) fix = new ShapeFix_Shape(shape);
    fix->Perform();
    return fix->Shape();
}

TopoDS_Shape wireframe_fix(const TopoDS_Shape& shape)
{
    Handle(ShapeFix_Wireframe) wf = new ShapeFix_Wireframe(shape_fix(shape));
    wf->ModeDropSmallEdges() = Standard_True;
    wf->FixSmallEdges();
    wf->FixWireGaps();
    return wf->Shape();
}

TopoDS_Shape unify_fix(const TopoDS_Shape& shape)
{
    ShapeUpgrade_UnifySameDomain unify(shape_fix(shape), Standard_True, Standard_True, Standard_False);
    unify.Build();
    return unify.Shape();
}

// ShapeFix_Face on every face, the faces replaced in the shape.
TopoDS_Shape face_fix(const TopoDS_Shape& shape)
{
    Handle(ShapeBuild_ReShape) reshape = new ShapeBuild_ReShape;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        ShapeFix_Face fix(TopoDS::Face(ex.Current()));
        fix.FixMissingSeamMode()  = 1;
        fix.FixSmallAreaWireMode() = 1;
        fix.FixSplitFaceMode()    = 1;
        fix.Perform();
        if (!fix.Face().IsSame(ex.Current()))
            reshape->Replace(ex.Current(), fix.Face());
    }
    return reshape->Apply(shape);
}

// ShapeFix_Shape with the self-intersection fixes of the wires on and a fine precision.
TopoDS_Shape intersect_fix(const TopoDS_Shape& shape)
{
    Handle(ShapeFix_Shape) fix = new ShapeFix_Shape(BRepBuilderAPI_Copy(shape).Shape());
    fix->SetPrecision(1e-6);
    fix->SetMaxTolerance(1e-3);
    Handle(ShapeFix_Wire) wire = fix->FixFaceTool()->FixWireTool();
    wire->FixSelfIntersectionMode()              = 1;
    wire->FixIntersectingEdgesMode()             = 1;
    wire->FixNonAdjacentIntersectingEdgesMode()  = 1;
    wire->FixLackingMode()                       = 1;
    fix->Perform();
    return fix->Shape();
}

// Limits the tolerances of the shape, then ShapeFix_Shape.
TopoDS_Shape tolerance_fix(const TopoDS_Shape& shape)
{
    TopoDS_Shape copy = BRepBuilderAPI_Copy(shape).Shape();
    ShapeFix_ShapeTolerance tolerance;
    tolerance.LimitTolerance(copy, 1e-7, 1e-4);
    return shape_fix(copy);
}

// Projects the pcurves of all edges again onto their faces, then ShapeFix_Shape.
TopoDS_Shape pcurve_fix(const TopoDS_Shape& shape)
{
    TopoDS_Shape copy = BRepBuilderAPI_Copy(shape).Shape();
    ShapeFix_Edge edge_fix;
    for (TopExp_Explorer f(copy, TopAbs_FACE); f.More(); f.Next()) {
        const TopoDS_Face face = TopoDS::Face(f.Current());
        for (TopExp_Explorer e(face, TopAbs_EDGE); e.More(); e.Next()) {
            const TopoDS_Edge edge = TopoDS::Edge(e.Current());
            if (BRep_Tool::Degenerated(edge))
                continue;
            edge_fix.FixRemovePCurve(edge, face);
            edge_fix.FixAddPCurve(edge, face, Standard_False, 1e-6);
        }
    }
    return shape_fix(copy);
}

// Describes each face which has no triangulation after the meshing of OCCTWrapper.cpp, and
// which of the retries recovers it.
void diagnose(const TopoDS_Shape& shape, const Params& params)
{
    BRepTools::Clean(shape);
    mesh(shape, params);
    int index = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next(), ++index) {
        const TopoDS_Face face = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        if (!BRep_Tool::Triangulation(face, loc).IsNull())
            continue;
        GProp_GProps props;
        BRepGProp::SurfaceProperties(face, props);
        Standard_Real u0, u1, v0, v1;
        BRepTools::UVBounds(face, u0, u1, v0, v1);
        int wires = 0, edges = 0, degenerated = 0, small = 0, gaps3d = 0, gaps2d = 0, self_int = 0, order = 0;
        double max_tol = BRep_Tool::Tolerance(face);
        for (TopExp_Explorer w(face, TopAbs_WIRE); w.More(); w.Next()) {
            ++wires;
            ShapeAnalysis_Wire saw(TopoDS::Wire(w.Current()), face, 1e-7);
            small += saw.CheckSmall(1e-4);
            gaps3d += saw.CheckGaps3d();
            gaps2d += saw.CheckGaps2d();
            self_int += saw.CheckSelfIntersection();
            order += saw.CheckOrder();
        }
        for (TopExp_Explorer e(face, TopAbs_EDGE); e.More(); e.Next()) {
            ++edges;
            const TopoDS_Edge edge = TopoDS::Edge(e.Current());
            degenerated += BRep_Tool::Degenerated(edge);
            max_tol = std::max(max_tol, BRep_Tool::Tolerance(edge));
        }
        BRepCheck_Analyzer check(face);
        std::printf("    FAILED FACE %d: %s, area %.4f, u [%.4f, %.4f] v [%.4f, %.4f], wires %d, edges %d "
                    "(degenerated %d), max tolerance %.2e, BRepCheck valid=%d, wire checks: small %d gaps3d %d "
                    "gaps2d %d self-intersection %d order %d\n",
                    index, surface_type(face), props.Mass(), u0, u1, v0, v1, wires, edges, degenerated, max_tol,
                    int(check.IsValid()), small, gaps3d, gaps2d, self_int, order);
        for (const Params& p : RETRIES) {
            BRepMesh_IncrementalMesh m(face, p.linear, p.relative, p.angular, false);
            const bool ok = !BRep_Tool::Triangulation(face, loc).IsNull();
            std::printf("      retry alone (%g, %g rad, relative %d): %s\n", p.linear, p.angular, int(p.relative),
                        ok ? "triangulated" : "no triangulation");
            if (ok)
                break;
        }
        ShapeFix_Face fix(face);
        fix.Perform();
        const TopoDS_Face fixed = fix.Face();
        BRepMesh_IncrementalMesh m(fixed, params.linear, params.relative, params.angular, false);
        std::printf("      ShapeFix_Face alone: %s\n",
                    BRep_Tool::Triangulation(fixed, loc).IsNull() ? "no triangulation" : "triangulated");
    }
}

struct Variant
{
    const char* name;
    std::function<TopoDS_Shape(const TopoDS_Shape&, const Params&)> run;
};


} // namespace

static double since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) {
        std::fprintf(stderr, "usage: measure_step FILE.step...\n");
        return 2;
    }
    const std::vector<std::pair<const char*, Params>> param_sets{
        {"wrapper default (0.005 mm, 1 rad)", {0.005, 1., false}},
        {"GUI medium (0.003 mm, 0.5 rad)", {0.003, 0.5, false}},
    };
    const std::vector<Variant> all_variants{
        {"as today", [](const TopoDS_Shape& s, const Params& p) { mesh(s, p); return s; }},
        {"ShapeFix_Shape", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = shape_fix(s); mesh(f, p); return f; }},
        {"retry failed faces", [](const TopoDS_Shape& s, const Params& p) { mesh(s, p); retry_failed(s, RETRIES); return s; }},
        {"ShapeFix + retry", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = shape_fix(s); mesh(f, p); retry_failed(f, RETRIES); return f; }},
        {"no surface deflection ctl", [](const TopoDS_Shape& s, const Params& p) { mesh_with(s, p, false, true); return s; }},
        {"no internal vertices", [](const TopoDS_Shape& s, const Params& p) { mesh_with(s, p, true, false); return s; }},
        {"ShapeFix_Face per face", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = face_fix(s); mesh(f, p); return f; }},
        {"ShapeFix self-intersection", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = intersect_fix(s); mesh(f, p); return f; }},
        {"limit tolerance+ShapeFix", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = tolerance_fix(s); mesh(f, p); return f; }},
        {"reproject pcurves+ShapeFix", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = pcurve_fix(s); mesh(f, p); return f; }},
        {"ShapeFix+Wireframe", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = wireframe_fix(s); mesh(f, p); return f; }},
        {"ShapeFix+Unify", [](const TopoDS_Shape& s, const Params& p) { TopoDS_Shape f = unify_fix(s); mesh(f, p); return f; }},
    };
    // MEASURE_VARIANTS=0,1,2 selects variants by index; the last two may not end on some files.
    std::vector<Variant> variants;
    if (const char* sel = std::getenv("MEASURE_VARIANTS")) {
        std::stringstream ss(sel);
        std::string item;
        while (std::getline(ss, item, ','))
            variants.push_back(all_variants.at(std::stoi(item)));
    } else {
        variants = all_variants;
    }

    for (int a = 1; a < argc; ++a) {
        const char* path = argv[a];
        Handle(TDocStd_Document) doc;
        Handle(XCAFApp_Application) app = XCAFApp_Application::GetApplication();
        app->NewDocument("MDTV-XCAF", doc);
        if (std::getenv("MEASURE_PLAIN")) {
            // The plain reader, the whole file as one shape, to compare with the XCAF path.
            STEPControl_Reader plain;
            if (plain.ReadFile(path) != IFSelect_RetDone) {
                std::printf("FILE %s: cannot read\n", path);
                continue;
            }
            plain.TransferRoots();
            const TopoDS_Shape one = plain.OneShape();
            for (const auto& [pname, params] : param_sets) {
                BRepTools::Clean(one);
                mesh(one, params);
                const Count c = count(one);
                std::printf("PLAIN READER %s %s: faces %d failed %d open_edges %ld\n", path, pname, c.faces, c.failed,
                            c.open_edges);
            }
            continue;
        }
        const auto t_read = std::chrono::steady_clock::now();
        STEPCAFControl_Reader reader;
        reader.SetNameMode(true);
        if (reader.ReadFile(path) != IFSelect_RetDone) {
            std::printf("FILE %s: cannot read\n", path);
            continue;
        }
        std::printf("STAGE read %.2fs\n", since(t_read));
        const auto t_transfer = std::chrono::steady_clock::now();
        if (!reader.Transfer(doc)) {
            std::printf("FILE %s: cannot transfer\n", path);
            continue;
        }
        std::printf("STAGE transfer %.2fs\n", since(t_transfer));
        Handle(XCAFDoc_ShapeTool) tool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
        TDF_LabelSequence top;
        tool->GetFreeShapes(top);
        std::vector<NamedSolid> solids;
        for (Standard_Integer i = 1; i <= top.Length(); ++i)
            named_solids(TopLoc_Location{}, tool, top.Value(i), solids);

        const char* base = std::strrchr(path, '/');
        std::printf("FILE %s: %zu solids\n", base ? base + 1 : path, solids.size());
        for (size_t s = 0; s < solids.size(); ++s) {
            const auto t_check = std::chrono::steady_clock::now();
            BRepCheck_Analyzer check(solids[s].solid);
            int faces = 0;
            for (TopExp_Explorer ex(solids[s].solid, TopAbs_FACE); ex.More(); ex.Next())
                ++faces;
            std::printf("  SOLID %zu '%s': %d faces, BRepCheck valid=%d (%.2fs)\n", s, solids[s].name.c_str(), faces,
                        int(check.IsValid()), since(t_check));
        }
        for (size_t s = 0; s < solids.size(); ++s) {
            std::printf("  DIAGNOSIS solid %zu, wrapper default parameters\n", s);
            diagnose(solids[s].solid, param_sets.front().second);
        }
        for (const auto& [pname, params] : param_sets) {
            std::printf("  PARAMS %s\n", pname);
            for (const Variant& v : variants) {
                std::printf("    > %s\n", v.name);
                Count total;
                std::string per_solid;
                for (size_t s = 0; s < solids.size(); ++s) {
                    const TopoDS_Shape shape = solids[s].solid;
                    BRepTools::Clean(shape); // drop the triangulation of the previous variant
                    const auto t0 = std::chrono::steady_clock::now();
                    const TopoDS_Shape meshed = v.run(shape, params);
                    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                    const Count c = count(meshed);
                    total.faces += c.faces;
                    total.failed += c.failed;
                    total.empty += c.empty;
                    total.triangles += c.triangles;
                    total.open_edges += c.open_edges;
                    total.flipped_edges += c.flipped_edges;
                    total.volume += c.volume;
                    total.seconds += sec;
                    for (const auto& [type, n] : c.failed_types)
                        total.failed_types[type] += n;
                    if (c.failed || c.open_edges || c.flipped_edges || c.volume < 0.)
                        per_solid += "      solid " + std::to_string(s) + ": faces " + std::to_string(c.faces)
                            + ", failed " + std::to_string(c.failed) + ", open edges " + std::to_string(c.open_edges)
                            + ", flipped edges " + std::to_string(c.flipped_edges) + ", volume "
                            + std::to_string(c.volume) + "\n";
                }
                std::string types;
                for (const auto& [type, n] : total.failed_types)
                    types += " " + type + ":" + std::to_string(n);
                std::printf("    %-26s faces %5d failed %4d empty %3d triangles %8ld open_edges %6ld flipped_edges %6ld volume %.1f time %.2fs%s%s\n",
                            v.name, total.faces, total.failed, total.empty, total.triangles, total.open_edges,
                            total.flipped_edges, total.volume, total.seconds, types.empty() ? "" : "  failed types:", types.c_str());
                std::fputs(per_solid.c_str(), stdout);
            }
        }
        app->Close(doc);
    }
    return 0;
}
