// #251 step 1: measuring harness (not product code).
// Generated models only. Each scenario runs the GUI round trip several times:
//   object (+ negative volume) -> export STL (as MeshExportLogic::mesh_for_object_export)
//   -> load STL (as the import: load_stl + center_around_origin) -> add the next negative volume -> ...
// For every export it records whether merge_object_volumes() failed (positive parts fallback),
// which CSG part was rejected by which check, and the self-intersection / degenerate counts
// of the parts. For failing exports it then measures CGAL repairs of the rejected parts.

#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MergeObjectVolumes.hpp"
#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <CGAL/Exact_predicates_inexact_constructions_kernel.h>
#include <CGAL/Polygon_mesh_processing/corefinement.h>
#include <CGAL/Polygon_mesh_processing/measure.h>
#include <CGAL/Polygon_mesh_processing/orient_polygon_soup.h>
#include <CGAL/Polygon_mesh_processing/orientation.h>
#include <CGAL/Polygon_mesh_processing/polygon_soup_to_polygon_mesh.h>
#include <CGAL/Polygon_mesh_processing/repair.h>
#include <CGAL/Polygon_mesh_processing/repair_polygon_soup.h>
#include <CGAL/Polygon_mesh_processing/repair_self_intersections.h>
#include <CGAL/Polygon_mesh_processing/self_intersections.h>
#include <CGAL/Polygon_mesh_processing/shape_predicates.h>
#include <CGAL/Surface_mesh.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace Slic3r;
using Domain::ModelObject;
using Domain::ModelVolume;
using Domain::ModelVolumeType;
using Domain::Transform3d;
using Domain::TriangleMesh;
using Domain::Vec3d;
namespace TM  = Biz::Algorithms::TriangleMesh;
namespace PMP = CGAL::Polygon_mesh_processing;

using K    = CGAL::Exact_predicates_inexact_constructions_kernel;
using Mesh = CGAL::Surface_mesh<K::Point_3>;

static std::string OUT = ".";
static bool EXPORT_FIX = false; // clean the final float mesh before writing it (step 2 candidate)

// ---------------------------------------------------------------- CGAL helpers

struct Built
{
    Mesh m;
    size_t failed_faces = 0;
};

// Same as MeshBoolean triangle_mesh_to_cgal, but counts the faces add_face() refused.
static Built to_cgal(const indexed_triangle_set& its)
{
    Built b;
    for (const auto& v : its.vertices) b.m.add_vertex(K::Point_3(v.x(), v.y(), v.z()));
    for (const auto& f : its.indices) {
        if (b.m.add_face(Mesh::Vertex_index(f[0]), Mesh::Vertex_index(f[1]), Mesh::Vertex_index(f[2])) ==
            Mesh::null_face())
            ++b.failed_faces;
    }
    if (PMP::remove_isolated_vertices(b.m) > 0) b.m.collect_garbage();
    return b;
}

static indexed_triangle_set to_its(const Mesh& m)
{
    indexed_triangle_set its;
    std::vector<int> map(m.number_of_vertices() + m.number_of_removed_vertices(), -1);
    for (auto v : m.vertices()) {
        map[v] = int(its.vertices.size());
        const auto& p = m.point(v);
        its.vertices.emplace_back(float(p.x()), float(p.y()), float(p.z()));
    }
    for (auto f : m.faces()) {
        Domain::Index3 t;
        int i = 0;
        for (auto v : m.vertices_around_face(m.halfedge(f))) {
            if (i < 3) t[i] = map[v];
            ++i;
        }
        if (i == 3) its.indices.push_back(t);
    }
    return its;
}

struct Diag
{
    size_t faces = 0, failed_faces = 0, si_pairs = 0, degenerate = 0, needles = 0;
    bool closed = false, bounds = false;
    double volume = 0.;
    double min_edge = 1e30;
};

static Diag diagnose(const indexed_triangle_set& its)
{
    Diag d;
    Built b       = to_cgal(its);
    d.faces       = b.m.number_of_faces();
    d.failed_faces = b.failed_faces;
    d.closed      = CGAL::is_closed(b.m);
    std::vector<std::pair<Mesh::Face_index, Mesh::Face_index>> pairs;
    PMP::self_intersections(faces(b.m), b.m, std::back_inserter(pairs));
    d.si_pairs = pairs.size();
    for (auto f : b.m.faces()) {
        if (PMP::is_degenerate_triangle_face(f, b.m)) ++d.degenerate;
        else if (PMP::is_needle_triangle_face(f, b.m, 1e4) != Mesh::null_halfedge()) ++d.needles;
    }
    for (auto e : b.m.edges()) d.min_edge = std::min(d.min_edge, double(PMP::edge_length(b.m.halfedge(e), b.m)));
    if (d.closed && d.si_pairs == 0) {
        d.bounds = PMP::does_bound_a_volume(b.m);
        d.volume = PMP::volume(b.m);
    }
    return d;
}

static std::string diag_str(const Diag& d)
{
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "faces %zu refused %zu closed %d si_pairs %zu degenerate %zu needles %zu min_edge %.3g bounds %d vol %.2f",
                  d.faces, d.failed_faces, int(d.closed), d.si_pairs, d.degenerate, d.needles, d.min_edge,
                  int(d.bounds), d.volume);
    return buf;
}

// The product check, part by part (check_csgmesh_booleans).
static const char* product_check(const indexed_triangle_set& its)
{
    Built b = to_cgal(its);
    if (b.m.is_empty()) return "empty";
    if (PMP::does_self_intersect(b.m)) return "self-intersects";
    if (!(CGAL::is_closed(b.m) && PMP::does_bound_a_volume(b.m))) return "does-not-bound-a-volume";
    return nullptr;
}

// ---------------------------------------------------------------- repairs

using Repair = std::function<bool(const indexed_triangle_set&, Mesh&)>;

static bool repair_none(const indexed_triangle_set& its, Mesh& out)
{
    Built b = to_cgal(its);
    out     = std::move(b.m);
    return true;
}

// Weld + drop degenerate faces with our own helpers, then rebuild.
static bool repair_weld(const indexed_triangle_set& its_in, Mesh& out)
{
    indexed_triangle_set its = its_in;
    TM::its_merge_vertices(its);
    TM::its_remove_degenerate_faces(its);
    TM::its_compactify_vertices(its);
    out = to_cgal(its).m;
    return true;
}

static bool report_exception(const char* what, const char* msg)
{
    std::printf("      %s threw: %s\n", what, msg);
    return false;
}

static bool repair_remove_si_np(const indexed_triangle_set& its, Mesh& out, bool preserve_genus)
{
    out = to_cgal(its).m;
    try {
        return PMP::experimental::remove_self_intersections(out, PMP::parameters::preserve_genus(preserve_genus));
    } catch (const std::exception& e) {
        return report_exception("remove_self_intersections", e.what());
    }
}
static bool repair_remove_si(const indexed_triangle_set& its, Mesh& out) { return repair_remove_si_np(its, out, true); }
static bool repair_remove_si_free(const indexed_triangle_set& its, Mesh& out) { return repair_remove_si_np(its, out, false); }

static bool repair_autorefine(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    try {
        PMP::experimental::autorefine(out);
        return true;
    } catch (const std::exception& e) {
        return report_exception("autorefine", e.what());
    }
}

static bool repair_autorefine_remove(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    try {
        return PMP::experimental::autorefine_and_remove_self_intersections(out);
    } catch (const std::exception& e) {
        return report_exception("autorefine_and_remove_self_intersections", e.what());
    }
}

// Collapse / flip the needles and caps the float rounding folded over.
static bool almost_degenerate(Mesh& out, bool tight = false, double thr = 1e-3)
{
    try {
        const bool r = tight ? PMP::remove_almost_degenerate_faces(
                                   out, PMP::parameters::collapse_length_threshold(thr).flip_triangle_height_threshold(thr))
                             : PMP::remove_almost_degenerate_faces(out);
        out.collect_garbage();
        return r;
    } catch (const std::exception& e) {
        return report_exception("remove_almost_degenerate_faces", e.what());
    }
}
static bool repair_almost_degenerate(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    almost_degenerate(out);
    return true;
}
static bool repair_almost_degenerate_remove_si(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    almost_degenerate(out);
    try {
        if (PMP::does_self_intersect(out))
            return PMP::experimental::remove_self_intersections(out, PMP::parameters::preserve_genus(false));
        return true;
    } catch (const std::exception& e) {
        return report_exception("remove_self_intersections", e.what());
    }
}

static bool repair_tight(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    almost_degenerate(out, true);
    return true;
}
static bool repair_tight_1e2(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    almost_degenerate(out, true, 1e-2);
    return true;
}
static bool repair_tight_5e2(const indexed_triangle_set& its, Mesh& out)
{
    out = to_cgal(its).m;
    almost_degenerate(out, true, 5e-2);
    return true;
}

struct Variant
{
    const char* name;
    Repair repair;
    bool lenient = false; // keep a self-intersecting part and let the boolean decide
};

static const std::vector<Variant> VARIANTS = {
    {"none", repair_none},
    {"weld+degenerate", repair_weld},
    {"remove_self_intersections", repair_remove_si},
    {"remove_si(preserve_genus=0)", repair_remove_si_free},
    {"autorefine", repair_autorefine},
    {"autorefine_and_remove_si", repair_autorefine_remove},
    {"almost_degenerate", repair_almost_degenerate},
    {"almost_degenerate+remove_si", repair_almost_degenerate_remove_si},
    {"almost_degenerate(tight 1e-3)", repair_tight},
    {"almost_degenerate(tight 1e-2)", repair_tight_1e2},
    {"almost_degenerate(tight 5e-2)", repair_tight_5e2},
    {"lenient(no SI pre-check)", repair_none, true},
};

// Which faces intersect: adjacent (sharing a vertex) or apart, and their shape.
static void si_details(const indexed_triangle_set& its)
{
    Built b = to_cgal(its);
    std::vector<std::pair<Mesh::Face_index, Mesh::Face_index>> pairs;
    PMP::self_intersections(faces(b.m), b.m, std::back_inserter(pairs));
    size_t shown = 0;
    for (auto [f, g] : pairs) {
        std::vector<Mesh::Vertex_index> vf, vg;
        for (auto v : b.m.vertices_around_face(b.m.halfedge(f))) vf.push_back(v);
        for (auto v : b.m.vertices_around_face(b.m.halfedge(g))) vg.push_back(v);
        int shared = 0;
        for (auto v : vf) shared += std::count(vg.begin(), vg.end(), v);
        auto tri = [&](const std::vector<Mesh::Vertex_index>& vs) {
            return K::Triangle_3(b.m.point(vs[0]), b.m.point(vs[1]), b.m.point(vs[2]));
        };
        const auto tf = tri(vf), tg = tri(vg);
        const auto nf = CGAL::normal(tf[0], tf[1], tf[2]), ng = CGAL::normal(tg[0], tg[1], tg[2]);
        const double cosang = (nf * ng) / std::sqrt(nf.squared_length() * ng.squared_length());
        if (shown++ < 8)
            std::printf("      si pair: shared vertices %d, areas %.3g / %.3g, normals cos %.6f, at (%.3f %.3f %.3f)\n", shared,
                        std::sqrt(tf.squared_area()), std::sqrt(tg.squared_area()), cosang, tf[0].x(), tf[0].y(), tf[0].z());
    }
}

// ---------------------------------------------------------------- CSG like MergeObjectVolumes

struct Part
{
    indexed_triangle_set its; // in object coordinates
    bool difference = false;
    std::string label;
};

// model_to_csgmesh without the stack frames: a split volume contributes its shells.
static std::vector<Part> csg_parts(const ModelObject& mo)
{
    std::vector<Part> parts;
    for (const ModelVolume* vol : mo.volumes) {
        if (!vol->is_model_part() && !vol->is_negative_volume()) continue;
        const bool neg = vol->is_negative_volume();
        auto add = [&](indexed_triangle_set its, bool inner, const std::string& lab)
        {
            its_transform(its, vol->get_matrix().cast<float>(), true);
            parts.push_back({std::move(its), neg != inner, lab});
        };
        bool failed = false;
        std::vector<indexed_triangle_set> un, di;
        if (TM::its_is_splittable(vol->mesh().its)) {
            for (auto& its : TM::its_split(vol->mesh().its)) {
                const double v = Domain::its_volume(its);
                if (std::abs(v) <= 1.) { failed = true; continue; }
                if (v > 0) un.push_back(std::move(its));
                else { Domain::its_flip_triangles(its); di.push_back(std::move(its)); }
            }
            if (!failed) {
                int k = 0;
                for (auto& its : un) add(std::move(its), false, vol->name + "#" + std::to_string(k++));
                for (auto& its : di) add(std::move(its), true, vol->name + "#" + std::to_string(k++) + "(inner)");
                continue;
            }
        }
        add(vol->mesh().its, false, vol->name);
    }
    return parts;
}

struct CsgResult
{
    bool ok = false;
    std::string why;
    double volume = 0.;
    Diag result_double;      // CGAL result before the float conversion
    Diag result_float;       // after the float conversion
    Diag result_cleaned;     // remove_almost_degenerate_faces in double, then float
    Diag result_float_tight; // float, then the tight cleanup, then float again
};

static CsgResult run_csg(const std::vector<Part>& parts, const Variant& variant, bool verbose)
{
    CsgResult r;
    std::vector<Mesh> meshes(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        const char* why = product_check(parts[i].its);
        if (why == nullptr || (variant.lenient && std::string(why) == "self-intersects")) {
            meshes[i] = to_cgal(parts[i].its).m;
            continue;
        }
        if (verbose) std::printf("      part %s rejected: %s\n", parts[i].label.c_str(), why);
        Mesh fixed;
        const auto t0 = std::chrono::steady_clock::now();
        const bool done = variant.repair(parts[i].its, fixed);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const bool good = done && !fixed.is_empty() && CGAL::is_closed(fixed) && !PMP::does_self_intersect(fixed) &&
                          PMP::does_bound_a_volume(fixed);
        if (verbose && variant.repair != nullptr && std::string(variant.name) != "none")
            std::printf("      repair %s on %s: %s (%.1f ms), signed volume %.2f -> %.2f -> %s\n", variant.name,
                        parts[i].label.c_str(), good ? "accepted" : "still rejected", ms,
                        double(Domain::its_volume(parts[i].its)), double(Domain::its_volume(to_its(fixed))),
                        diag_str(diagnose(to_its(fixed))).c_str());
        if (!good) {
            r.why = parts[i].label + ": " + why;
            return r;
        }
        meshes[i] = std::move(fixed);
    }
    // Union all positive parts, then subtract all negative ones (the product order per volume is
    // equivalent for these models: one positive volume, negative volumes after it).
    Mesh acc;
    bool have = false;
    const auto p = PMP::parameters::throw_on_self_intersection(true);
    try {
        for (int pass = 0; pass < 2; ++pass)
            for (size_t i = 0; i < parts.size(); ++i) {
                if (parts[i].difference != (pass == 1)) continue;
                if (!have) { acc = meshes[i]; have = true; continue; }
                Mesh res;
                const bool ok = pass == 0 ? PMP::corefine_and_compute_union(acc, meshes[i], res, p, p)
                                          : PMP::corefine_and_compute_difference(acc, meshes[i], res, p, p);
                if (!ok) { r.why = "boolean with " + parts[i].label + " returned false"; return r; }
                acc = std::move(res);
            }
    } catch (const std::exception& e) {
        r.why = std::string("boolean threw: ") + e.what();
        return r;
    }
    r.ok            = true;
    r.volume        = PMP::volume(acc);
    {
        std::vector<std::pair<Mesh::Face_index, Mesh::Face_index>> pairs;
        PMP::self_intersections(faces(acc), acc, std::back_inserter(pairs));
        r.result_double.si_pairs = pairs.size();
        r.result_double.faces    = acc.number_of_faces();
    }
    r.result_float = diagnose(to_its(acc));
    {
        Mesh c = acc;
        almost_degenerate(c);
        r.result_cleaned = diagnose(to_its(c));
        Mesh t = to_cgal(to_its(acc)).m;
        almost_degenerate(t, true);
        r.result_float_tight = diagnose(to_its(t));
    }
    return r;
}

// ---------------------------------------------------------------- scenario driver

static TriangleMesh mesh_of(indexed_triangle_set its) { return TM::construct(its); }

static Transform3d trafo(Vec3d offset, Vec3d rot = Vec3d::Zero())
{
    Transform3d t = Transform3d::Identity();
    t.translate(offset);
    t.rotate(Eigen::AngleAxisd(rot.z(), Vec3d::UnitZ()) * Eigen::AngleAxisd(rot.y(), Vec3d::UnitY()) *
             Eigen::AngleAxisd(rot.x(), Vec3d::UnitX()));
    return t;
}

struct Step
{
    std::string name;
    std::function<indexed_triangle_set()> mesh;
    ModelVolumeType type;
    Transform3d t;
};

struct Scenario
{
    std::string name;
    indexed_triangle_set base;
    std::vector<std::vector<Step>> rounds; // volumes added before export 1, 2, ...
    int instances = 1;
};

static double positive_volume(const ModelObject& mo)
{
    double v = 0;
    for (const ModelVolume* vol : mo.volumes)
        if (vol->is_model_part()) {
            TriangleMesh m(vol->mesh());
            m.transform(vol->get_matrix(), true);
            v += Domain::its_volume(m.its);
        }
    return v;
}

static void run_scenario(const Scenario& sc)
{
    std::printf("\n=== scenario %s\n", sc.name.c_str());
    std::unique_ptr<Domain::Model> model = std::make_unique<Domain::Model>();
    ModelObject* obj = model->add_object();
    {
        ModelVolume* v = Biz::Algorithms::ModelObject::add_volume(obj, mesh_of(sc.base), ModelVolumeType::MODEL_PART);
        v->name        = "base";
    }
    Biz::Algorithms::ModelObject::center_around_origin(*obj);
    for (int i = 0; i < sc.instances; ++i) obj->add_instance()->set_offset(Vec3d(100. + 60. * i, 100., 10.));

    for (size_t round = 0; round < sc.rounds.size(); ++round) {
        for (const Step& s : sc.rounds[round]) {
            ModelVolume* v = Biz::Algorithms::ModelObject::add_volume(obj, mesh_of(s.mesh()), s.type);
            v->name        = s.name;
            v->set_transformation(s.t);
        }
        std::printf("-- export %zu: volumes", round + 1);
        for (const ModelVolume* v : obj->volumes)
            std::printf(" %s%s", v->name.c_str(), v->is_negative_volume() ? "(neg)" : "");
        std::printf("\n");

        // The product path.
        std::optional<TriangleMesh> merged = Biz::CGAL::Algorithms::merge_object_volumes(*obj);
        const bool fallback  = !merged.has_value() || merged->empty();
        const double pos_vol = positive_volume(*obj);
        std::printf("   product merge_object_volumes: %s; volume %.2f, positive parts %.2f -> holes %s\n",
                    fallback ? "FAILED (positive parts fallback)" : "ok",
                    fallback ? pos_vol : double(Domain::its_volume(merged->its)), pos_vol,
                    fallback ? "LOST" : (Domain::its_volume(merged->its) < pos_vol - 0.5 ? "kept" : "none?"));

        // Parts as checked by check_csgmesh_booleans.
        const std::vector<Part> parts = csg_parts(*obj);
        for (const Part& p : parts) {
            const char* why = product_check(p.its);
            std::printf("   part %-14s %s %s | %s\n", p.label.c_str(), p.difference ? "minus" : "plus ",
                        why ? why : "accepted", diag_str(diagnose(p.its)).c_str());
            if (why) si_details(p.its);
        }

        // The harness pipeline per variant.
        for (const Variant& var : VARIANTS) {
            const auto t0     = std::chrono::steady_clock::now();
            const CsgResult r = run_csg(parts, var, true);
            const double ms   = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (r.ok)
                std::printf("   variant %-26s ok: volume %.2f (positive %.2f), result si_pairs double %zu -> float %zu, "
                            "float degenerate %zu needles %zu (%.0f ms); export-side cleanup: float si %zu degenerate %zu needles %zu vol %.2f; float+tight: si %zu degenerate %zu needles %zu vol %.2f\n",
                            var.name, r.volume, pos_vol, r.result_double.si_pairs, r.result_float.si_pairs,
                            r.result_float.degenerate, r.result_float.needles, ms, r.result_cleaned.si_pairs,
                            r.result_cleaned.degenerate, r.result_cleaned.needles, r.result_cleaned.volume,
                            r.result_float_tight.si_pairs, r.result_float_tight.degenerate, r.result_float_tight.needles,
                            r.result_float_tight.volume);
            else
                std::printf("   variant %-26s FAILED: %s (%.0f ms)\n", var.name, r.why.c_str(), ms);
            if (!fallback && std::string(var.name) == "none") break; // nothing to repair
        }

        // Export as mesh_for_object_export (all instances), store and load the STL as the GUI does.
        TriangleMesh volumes_mesh;
        if (!fallback) volumes_mesh = *merged;
        else
            for (const ModelVolume* v : obj->volumes)
                if (v->is_model_part()) {
                    TriangleMesh m(v->mesh());
                    m.transform(v->get_matrix(), true);
                    volumes_mesh.merge(m);
                }
        std::printf("   product mesh in object coordinates (before the instance transform): %s\n",
                    diag_str(diagnose(volumes_mesh.its)).c_str());
        TriangleMesh out;
        for (const Domain::ModelInstance* inst : obj->instances) {
            TriangleMesh m = volumes_mesh;
            m.transform(inst->get_matrix(), true);
            out.merge(m);
        }
        if (EXPORT_FIX) {
            const Diag before = diagnose(out.its);
            if (before.si_pairs > 0 || before.degenerate > 0) {
                Mesh t = to_cgal(out.its).m;
                almost_degenerate(t, true, 1e-2);
                indexed_triangle_set fixed = to_its(t);
                const Diag after = diagnose(fixed);
                std::printf("   export fix: si %zu degenerate %zu -> si %zu degenerate %zu, signed volume %.3f -> %.3f\n",
                            before.si_pairs, before.degenerate, after.si_pairs, after.degenerate,
                            double(Domain::its_volume(out.its)), double(Domain::its_volume(fixed)));
                if (after.si_pairs == 0) out = TM::construct(fixed);
            }
        }
        const std::string path = OUT + "/" + sc.name + "-export" + std::to_string(round + 1) + ".stl";
        Biz::store_stl(path, out, true);
        std::printf("   exported %s: %s\n", path.substr(path.rfind('/') + 1).c_str(), diag_str(diagnose(out.its)).c_str());
        if (diagnose(out.its).si_pairs > 0) si_details(out.its);
        auto loaded = Biz::load_stl(path);
        if (!loaded) { std::printf("   load failed: %s\n", loaded.error().c_str()); return; }
        std::printf("   re-imported:      %s (repair: edges fixed %d, degenerate %d, removed %d, reversed %d)\n",
                    diag_str(diagnose(loaded->its)).c_str(), loaded->stats().repaired_errors.edges_fixed,
                    loaded->stats().repaired_errors.degenerate_facets, loaded->stats().repaired_errors.facets_removed,
                    loaded->stats().repaired_errors.facets_reversed);

        model = std::make_unique<Domain::Model>();
        obj   = model->add_object();
        ModelVolume* v = Biz::Algorithms::ModelObject::add_volume(obj, std::move(*loaded), ModelVolumeType::MODEL_PART);
        v->name        = "import" + std::to_string(round + 1);
        Biz::Algorithms::ModelObject::center_around_origin(*obj);
        obj->add_instance()->set_offset(Vec3d(100., 100., 10.));
    }
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) OUT = argv[1];
    const auto NEG = ModelVolumeType::NEGATIVE_VOLUME;
    const auto POS = ModelVolumeType::MODEL_PART;
    auto cyl = [](double r, double h) { return [=] { return TM::its_make_cylinder(r, h); }; };
    auto box = [](double x, double y, double z) { return [=] { return TM::its_make_cube(x, y, z); }; };
    // its_make_cube has its corner at the origin, its_make_cylinder its base centre: offsets below
    // place them; the base cube 30 x 20 x 10 is centred around the origin on import.
    const Vec3d odd_rot(0.3, 0.2, 0.7);

    std::vector<Scenario> sc;
    // A: axis-aligned through holes (the lead's description).
    sc.push_back({"A-aligned", TM::its_make_cube(30, 20, 10),
                  {{{"negcyl1", cyl(3, 12), NEG, trafo({-8, 0, -6})}},
                   {{"negbox2", box(5, 5, 12), NEG, trafo({2, -2.5, -6})}},
                   {{"negcyl3", cyl(2, 12), NEG, trafo({10, 5, -6})}}}});
    // B: rotated negatives, odd offsets.
    sc.push_back({"B-rotated", TM::its_make_cube(30, 20, 10),
                  {{{"negcyl1", cyl(3, 16), NEG, trafo({-8.137, 0.271, -1.0}, odd_rot)}},
                   {{"negbox2", box(5, 5, 16), NEG, trafo({3.141, -2.718, -8.0}, {0.11, 0.07, 0.41})}},
                   {{"negcyl3", cyl(2, 16), NEG, trafo({10.31, 4.47, -8.0}, {0.05, -0.17, 0.0})}}}});
    // C: the reporter's steps: a positive box part first (all positive: shells concatenated), then
    // a negative cylinder, then another.
    sc.push_back({"C-reporter", TM::its_make_cube(30, 20, 10),
                  {{{"posbox", box(12, 12, 6), POS, trafo({8.3, -3.7, 2.1}, {0.0, 0.0, 0.33})}},
                   {{"negcyl2", cyl(3, 20), NEG, trafo({-6.17, 1.23, -10.0}, {0.21, 0.0, 0.0})}},
                   {{"negcyl3", cyl(2, 20), NEG, trafo({12.4, 1.9, -10.0}, {0.0, 0.13, 0.0})}},
                   {{"negbox4", box(4, 4, 20), NEG, trafo({-1.0, -8.0, -10.0}, {0.0, 0.0, 0.25})}}}});
    // D: flush (coplanar) caps and faces.
    sc.push_back({"D-flush", TM::its_make_cube(30, 20, 10),
                  {{{"negcyl1", cyl(3, 10), NEG, trafo({-8, 0, -5})}},
                   {{"negbox2", box(5, 5, 10), NEG, trafo({10, -2.5, -5})}},
                   {{"negcyl3", cyl(2, 10), NEG, trafo({3, 6, -5})}}}});
    // E: two instances exported together (two shells 60 mm apart), negatives into each shell.
    sc.push_back({"E-instances", TM::its_make_cube(30, 20, 10),
                  {{{"negcyl1", cyl(3, 16), NEG, trafo({-8.137, 0.271, -1.0}, odd_rot)}},
                   {{"negbox2", box(5, 5, 16), NEG, trafo({-26.859, -2.718, -8.0}, {0.11, 0.07, 0.41})}},
                   {{"negcyl3", cyl(2, 16), NEG, trafo({40.31, 4.47, -8.0}, {0.05, -0.17, 0.0})}}},
                  2});
    // F: blind rotated holes.
    sc.push_back({"F-blind", TM::its_make_cube(30, 20, 10),
                  {{{"negcyl1", cyl(3, 6), NEG, trafo({-8.137, 0.271, 1.0}, {0.1, 0.05, 0.0})}},
                   {{"negbox2", box(5, 5, 6), NEG, trafo({3.141, -2.718, 1.0}, {0.03, 0.07, 0.41})}},
                   {{"negcyl3", cyl(2, 6), NEG, trafo({10.31, 4.47, 1.5}, {0.05, -0.17, 0.0})}}}});
    // Two more rounds for every scenario: further negative cylinders through the part at odd places.
    for (Scenario& s : sc) {
        const double dx = s.name[0] == 'E' ? 30. : 0.;
        s.rounds.push_back({{"negcyl_r4", cyl(1.7, 30), NEG, trafo({-12.31 + dx, -6.13, -15.0}, {0.07, 0.03, 0.0})}});
        s.rounds.push_back({{"negcyl_r5", cyl(1.3, 30), NEG, trafo({5.71 + dx, 7.29, -15.0}, {-0.04, 0.09, 0.0})}});
        s.rounds.push_back({{"negcyl_r6", cyl(1.1, 30), NEG, trafo({-3.33 + dx, 7.77, -15.0}, {0.02, -0.06, 0.0})}});
    }
    for (const Scenario& s : sc) run_scenario(s);
    std::printf("\n\n######## the same chains with the export fix (remove_almost_degenerate_faces, 0.01 mm, on the final float mesh before writing)\n");
    EXPORT_FIX = true;
    for (Scenario s : sc) { s.name = "fix-" + s.name; run_scenario(s); }
    std::printf("\n==> HARNESS DONE\n");
    return 0;
}
