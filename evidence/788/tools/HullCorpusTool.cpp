// Evidence tool for fork issue #788 (not part of the product).
//
// Added to the slic3r-biz-algorithms test target as a hidden test case. For every mesh in the files
// listed in HULL_MESHES (one path per line, STL or OBJ), for several placements and for heights at
// every 0.5 mm through the object, it prints one line per case with hashes of:
//   - its_convex_hull_2d_above() (the function the sequential check calls, default TBB split),
//   - its_convex_hull_2d_above_in_ranges() with one triangle per range (worst case split),
//   - the exact hull (convex_hull() of its_collect_mesh_projection_points_above()),
//   - ModelObject::convex_hull_2d() of a one-volume object (the arrange outline), on the z = 0 rows,
// and, for the first two, how far the exact hull reaches outside them (mm; -1 when they are empty
// although the exact hull is not) and the area they miss (mm2), and the number of points of the exact
// hull (2 for collinear points).
// With HULL_TIMING set, it also times its_convex_hull_2d_above() per mesh.
//
// Run: HULL_MESHES=list.txt slic3r-biz-algorithms-tests "[.hull_corpus]" > out.tsv

#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "admesh/stl.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace Slic3r;
using Domain::Polygon;
using Domain::Transform3d;
using Domain::Vec3d;

namespace {

indexed_triangle_set load_mesh(const std::string& path)
{
    indexed_triangle_set its;
    if (path.size() > 4 && (path.substr(path.size() - 4) == ".obj" || path.substr(path.size() - 4) == ".OBJ")) {
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream s(line);
            std::string tag;
            s >> tag;
            if (tag == "v") {
                float x, y, z;
                s >> x >> y >> z;
                its.vertices.emplace_back(x, y, z);
            } else if (tag == "f") {
                std::vector<int> face;
                std::string token;
                while (s >> token) {
                    face.push_back(std::stoi(token.substr(0, token.find('/'))) - 1);
                }
                for (size_t i = 1; i + 1 < face.size(); ++i) {
                    its.indices.push_back({face[0], face[i], face[i + 1]});
                }
            }
        }
        return its;
    }
    stl_file stl;
    if (!stl_open(&stl, path.c_str())) {
        return its;
    }
    Biz::Algorithms::TriangleMesh::trianglemesh_repair_on_import(stl);
    stl_generate_shared_vertices(&stl, its);
    return its;
}

uint64_t hash(const Polygon& polygon)
{
    uint64_t h = 1469598103934665603ull;
    const auto add = [&h](const int64_t v) {
        for (int i = 0; i < 8; ++i) {
            h ^= uint64_t((v >> (8 * i)) & 0xff);
            h *= 1099511628211ull;
        }
    };
    add(int64_t(polygon.points.size()));
    for (const Domain::Point& p : polygon.points) {
        add(p.x());
        add(p.y());
    }
    return h;
}

// Area of a polygon in mm2 (0 for fewer than 3 points).
double area_mm2(const Polygon& polygon)
{
    double a        = 0.;
    const size_t n  = polygon.points.size();
    for (size_t i = 0; n >= 3 && i < n; ++i) {
        const Domain::Point& p = polygon.points[i];
        const Domain::Point& q = polygon.points[(i + 1) % n];
        a += double(p.x()) * double(q.y()) - double(q.x()) * double(p.y());
    }
    return 0.5 * a * 1e-12;
}

// The largest distance in mm of a vertex of @p exact outside the convex polygon @p hull (counter-
// clockwise); -1 when @p hull has fewer than 3 points and @p exact has some.
double max_outside_mm(const Polygon& exact, const Polygon& hull)
{
    if (exact.points.empty()) {
        return 0.;
    }
    if (hull.points.size() < 3) {
        return -1.;
    }
    double worst   = 0.;
    const size_t n = hull.points.size();
    for (const Domain::Point& pt : exact.points) {
        const Domain::Vec2d p = pt.cast<double>();
        bool inside           = true;
        double best           = std::numeric_limits<double>::max();
        for (size_t i = 0; i < n; ++i) {
            const Domain::Vec2d a = hull.points[i].cast<double>();
            const Domain::Vec2d b = hull.points[(i + 1) % n].cast<double>();
            const Domain::Vec2d e = b - a;
            if (e.x() * (p - a).y() - e.y() * (p - a).x() < 0.) {
                inside = false;
            }
            const double t = std::clamp((p - a).dot(e) / std::max(e.squaredNorm(), 1.), 0., 1.);
            best           = std::min(best, (a + t * e - p).norm());
        }
        if (!inside) {
            worst = std::max(worst, best * 1e-6);
        }
    }
    return worst;
}

} // namespace

TEST_CASE("Hull corpus dump", "[.hull_corpus]")
{
    const char* list = std::getenv("HULL_MESHES");
    REQUIRE(list != nullptr);
    std::ifstream in(list);
    std::vector<std::string> files;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty()) {
            files.push_back(line);
        }
    }
    const bool timing = std::getenv("HULL_TIMING") != nullptr;
    // Placements: as is, rotated about Z, and tilted (sunk part below the bed is cut away).
    const std::vector<Vec3d> rotations{{0., 0., 0.}, {0., 0., 0.3}, {0.4, -0.2, 0.7}};

    std::printf("mesh\ttriangles\tplacement\tz\tpoints\tcheck\tgrain1\texact\tobject\tcheck_out_mm\tcheck_missing_mm2\tgrain1_out_mm\tgrain1_missing_mm2\texact_points\n");
    for (const std::string& file : files) {
        const indexed_triangle_set its = load_mesh(file);
        const std::string name         = file.substr(file.find_last_of('/') + 1);
        if (its.indices.empty()) {
            std::printf("%s\tLOAD_FAILED\n", name.c_str());
            continue;
        }
        for (size_t r = 0; r < rotations.size(); ++r) {
            Transform3d trafo = Transform3d::Identity();
            trafo.rotate(Eigen::AngleAxisd(rotations[r].z(), Vec3d::UnitZ()));
            trafo.rotate(Eigen::AngleAxisd(rotations[r].y(), Vec3d::UnitY()));
            trafo.rotate(Eigen::AngleAxisd(rotations[r].x(), Vec3d::UnitX()));
            // Put the lowest point on the bed; the tilted placement is sunk by a quarter of the height.
            float min_z = std::numeric_limits<float>::max(), max_z = std::numeric_limits<float>::lowest();
            for (const auto& v : its.vertices) {
                const float z = (trafo.cast<float>() * v).z();
                min_z         = std::min(min_z, z);
                max_z         = std::max(max_z, z);
            }
            const float sink = r == 2 ? 0.25f * (max_z - min_z) : 0.f;
            trafo.pretranslate(Vec3d{0., 0., double(-min_z - sink)});
            const Domain::Transform3f trafof = trafo.cast<float>();
            const float top                  = max_z - min_z - sink;

            Domain::Model model;
            Domain::ModelObject& object = *model.add_object();
            Biz::Algorithms::ModelObject::add_volume(&object, Biz::Algorithms::TriangleMesh::construct(its));
            const Polygon object_hull = Biz::Algorithms::ModelObject::convex_hull_2d(object, trafo);

            for (float z = 0.f; z <= top + 0.5f; z += 0.5f) {
                Domain::Points points;
                Biz::Algorithms::TriangleMesh::its_collect_mesh_projection_points_above(its, trafof, z, points);
                const size_t n      = points.size();
                const Polygon exact = Biz::Algorithms::Geometry::convex_hull(std::move(points));
                const Polygon check = Biz::Algorithms::TriangleMesh::its_convex_hull_2d_above(its, trafof, z);
                const Polygon grain1 = Biz::Algorithms::TriangleMesh::its_convex_hull_2d_above_in_ranges(its, trafof, z, 1);
                std::printf(
                    "%s\t%zu\t%zu\t%.1f\t%zu\t%016llx\t%016llx\t%016llx\t%016llx\t%.6f\t%.6f\t%.6f\t%.6f\t%zu\n", name.c_str(), its.indices.size(), r,
                    double(z), n, (unsigned long long) hash(check), (unsigned long long) hash(grain1),
                    (unsigned long long) hash(exact), z == 0.f ? (unsigned long long) hash(object_hull) : 0ull,
                    max_outside_mm(exact, check), area_mm2(exact) - area_mm2(check), max_outside_mm(exact, grain1),
                    area_mm2(exact) - area_mm2(grain1), exact.points.size()
                );
            }
        }
        if (timing) {
            const Domain::Transform3f trafof = Domain::Transform3f::Identity();
            float min_z                      = std::numeric_limits<float>::max();
            for (const auto& v : its.vertices) {
                min_z = std::min(min_z, v.z());
            }
            const int repeats = std::max(5, int(2000000 / std::max<size_t>(its.indices.size(), 1)));
            std::vector<double> runs;
            for (int round = 0; round < 7; ++round) {
                const auto start = std::chrono::steady_clock::now();
                size_t sink      = 0;
                for (int i = 0; i < repeats; ++i) {
                    sink += Biz::Algorithms::TriangleMesh::its_convex_hull_2d_above(its, trafof, min_z + 0.1f).size();
                }
                const auto stop = std::chrono::steady_clock::now();
                runs.push_back(std::chrono::duration<double, std::micro>(stop - start).count() / repeats);
                if (sink == size_t(-1)) {
                    std::printf("!");
                }
            }
            std::sort(runs.begin(), runs.end());
            std::fprintf(stderr, "TIMING\t%s\t%zu\t%.2f\n", name.c_str(), its.indices.size(), runs[runs.size() / 2]);
        }
    }
}
