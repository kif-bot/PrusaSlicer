#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>
#include <utility>
#include <vector>

using namespace Slic3r;
using Biz::Algorithms::Scaling::scaled;
using Biz::Algorithms::TriangleMesh::its_convex_hull_2d_above;
using Biz::Algorithms::TriangleMesh::its_convex_hull_2d_above_in_ranges;
using Domain::Polygon;
using Domain::Transform3d;
using Domain::Transform3f;
using Domain::Vec2d;
using Domain::Vec3d;
using Domain::Vec3f;

namespace {

// The hull of all points above z, collected in one piece.
Polygon exact_hull_above(const indexed_triangle_set& its, const Transform3f& trafo, const float z)
{
    Domain::Points points;
    Biz::Algorithms::TriangleMesh::its_collect_mesh_projection_points_above(its, trafo, z, points);
    return Biz::Algorithms::Geometry::convex_hull(std::move(points));
}

// A vertical sheet in the plane x = 10 mm: a strip of @p columns squares of 1 mm, 10 mm high. All its
// points project to one line.
indexed_triangle_set vertical_sheet(const int columns)
{
    indexed_triangle_set its;
    for (int i = 0; i <= columns; ++i) {
        its.vertices.emplace_back(10.f, float(i), 0.f);
        its.vertices.emplace_back(10.f, float(i), 10.f);
    }
    for (int i = 0; i < columns; ++i) {
        its.indices.push_back({2 * i, 2 * i + 2, 2 * i + 3});
        its.indices.push_back({2 * i, 2 * i + 3, 2 * i + 1});
    }
    return its;
}

// A ring of @p n segments whose walls meet in a rim 40 mm high, without a top face, as the base of
// the #96 project: at the height of the rim every triangle has only one or two points.
indexed_triangle_set rim_ring(const int n)
{
    indexed_triangle_set its;
    for (const auto& [radius, height] :
         {std::pair{30.f, 0.f}, std::pair{20.f, 0.f}, std::pair{25.f, 40.f}})
    {
        for (int i = 0; i < n; ++i) {
            const double angle = 2. * std::numbers::pi * i / n;
            its.vertices.emplace_back(
                float(radius * std::cos(angle)),
                float(radius * std::sin(angle)),
                height
            );
        }
    }
    for (int i = 0; i < n; ++i) {
        const int j     = (i + 1) % n;
        const int outer = 0;
        const int inner = n;
        const int rim   = 2 * n;
        its.indices.push_back({outer + i, outer + j, rim + j});
        its.indices.push_back({outer + i, rim + j, rim + i});
        its.indices.push_back({inner + j, inner + i, rim + i});
        its.indices.push_back({inner + j, rim + i, rim + j});
        its.indices.push_back({outer + i, inner + i, inner + j});
        its.indices.push_back({outer + i, inner + j, outer + j});
    }
    return its;
}

// A frustum of 100 mm over a 40 mm square, whose top is the base scaled by 0.5 about its first
// corner. Two of its side faces are vertical, so a single triangle of them projects to a segment.
indexed_triangle_set frustum()
{
    const std::array<Vec2d, 4>
        base{Vec2d{-20., -20.}, Vec2d{20., -20.}, Vec2d{20., 20.}, Vec2d{-20., 20.}};
    const int size = int(base.size());
    indexed_triangle_set its;
    for (const Vec2d& point : base) {
        its.vertices.emplace_back(float(point.x()), float(point.y()), 0.f);
    }
    for (const Vec2d& point : base) {
        const Vec2d top = base.front() + 0.5 * (point - base.front());
        its.vertices.emplace_back(float(top.x()), float(top.y()), 100.f);
    }
    for (int i = 1; i + 1 < size; ++i) {
        its.indices.push_back({0, i + 1, i});
        its.indices.push_back({size, size + i, size + i + 1});
    }
    for (int i = 0; i < size; ++i) {
        const int j = (i + 1) % size;
        its.indices.push_back({i, j, size + j});
        its.indices.push_back({i, size + j, size + i});
    }
    return its;
}

bool has_point_near(const Polygon& polygon, const Vec2d& point_mm, const double tolerance_mm)
{
    for (const Domain::Point& point : polygon.points) {
        if ((Vec2d{double(point.x()), double(point.y())}
             - Vec2d{scaled(point_mm.x()), scaled(point_mm.y())})
                .norm()
            < scaled(tolerance_mm))
        {
            return true;
        }
    }
    return false;
}

// A generator with the same sequence on every platform: std::mt19937 is specified exactly, while
// the standard distributions are not, so the values are mapped by hand.
class Random
{
public:
    explicit Random(const uint32_t seed) : m_engine{seed} {}

    // In [0, 1).
    double unit()
    {
        return double(m_engine()) / 4294967296.;
    }

    double uniform(const double min, const double max)
    {
        return min + (max - min) * unit();
    }

    // In [0, count).
    int index(const int count)
    {
        return int(unit() * count);
    }

private:
    std::mt19937 m_engine;
};

// A random set of triangles, not necessarily a closed mesh. Coordinates on a coarse grid make
// vertices at the cut height, vertical faces, collinear and duplicate points frequent.
indexed_triangle_set random_mesh(Random& random)
{
    indexed_triangle_set its;
    const int vertex_count = 3 + random.index(30);
    const bool grid        = random.index(2) == 0;
    for (int i = 0; i < vertex_count; ++i) {
        // Braced lists, so that the values are drawn in the same order on every compiler.
        const Vec3f vertex = grid ?
            Vec3f{
                float(random.index(5) * 10 - 20),
                float(random.index(5) * 10 - 20),
                float(random.index(5) * 10)
            } :
            Vec3f{
                float(random.uniform(-50., 50.)),
                float(random.uniform(-50., 50.)),
                float(random.uniform(0., 60.))
            };
        its.vertices.push_back(vertex);
    }
    const int triangle_count = 1 + random.index(40);
    for (int i = 0; i < triangle_count; ++i) {
        its.indices.push_back(
            {random.index(vertex_count), random.index(vertex_count), random.index(vertex_count)}
        );
    }
    return its;
}

Transform3f random_transformation(Random& random)
{
    Transform3d trafo = Transform3d::Identity();
    switch (random.index(3)) {
    case 0:
        break; // Keep the vertical faces and grid points.
    case 1:
        trafo.rotate(
            Eigen::AngleAxisd(random.uniform(-std::numbers::pi, std::numbers::pi), Vec3d::UnitZ())
        );
        break;
    default:
        trafo.rotate(
            Eigen::AngleAxisd(random.uniform(-std::numbers::pi, std::numbers::pi), Vec3d::UnitZ())
        );
        trafo.rotate(Eigen::AngleAxisd(random.uniform(-0.5, 0.5), Vec3d::UnitX()));
        trafo.rotate(Eigen::AngleAxisd(random.uniform(-0.5, 0.5), Vec3d::UnitY()));
        trafo.scale(
            Vec3d{random.uniform(0.5, 2.), random.uniform(0.5, 2.), random.uniform(0.5, 2.)}
        );
        break;
    }
    trafo.pretranslate(Vec3d{random.uniform(-100., 100.), random.uniform(-100., 100.), 0.});
    return trafo.cast<float>();
}

} // namespace

TEST_CASE(
    "Hull above a height keeps the points of a range without a hull",
    "[algorithms][convex_hull]"
)
{
    const indexed_triangle_set its = frustum();
    REQUIRE(its.indices.size() == 12);
    Transform3d trafo = Transform3d::Identity();
    trafo.rotate(Eigen::AngleAxisd(0.3, Vec3d::UnitZ()));
    const Transform3f trafof = trafo.cast<float>();
    const float z            = 33.f;

    const Polygon exact = exact_hull_above(its, trafof, z);
    // The crossing of the vertical face with the plane, a vertex of the hull.
    REQUIRE(has_point_near(exact, Vec2d{-21.12, 0.59}, 0.01));

    // One triangle per range: the triangle of the vertical face that has only two distinct points
    // above the plane has no hull of its own.
    for (const size_t grain_size : {size_t(1), size_t(2), size_t(3), size_t(5), size_t(12)}) {
        INFO("grain size " << grain_size);
        CHECK(its_convex_hull_2d_above_in_ranges(its, trafof, z, grain_size) == exact);
    }
    CHECK(its_convex_hull_2d_above(its, trafof, z) == exact);
}

TEST_CASE("Hull above a height is the hull of all points above it", "[algorithms][convex_hull]")
{
    Random random{788};
    int non_empty = 0;
    for (int mesh_index = 0; mesh_index < 300; ++mesh_index) {
        const indexed_triangle_set its = random_mesh(random);
        for (int trafo_index = 0; trafo_index < 3; ++trafo_index) {
            const Transform3f trafo = random_transformation(random);
            for (int height_index = 0; height_index < 4; ++height_index) {
                // Exactly at a transformed vertex (ties with the plane), or anywhere.
                const float z       = height_index < 2 ?
                          (trafo * its.vertices[random.index(int(its.vertices.size()))]).z() :
                          float(random.uniform(-10., 70.));
                const Polygon exact = exact_hull_above(its, trafo, z);
                non_empty += exact.points.empty() ? 0 : 1;
                INFO(
                    "mesh " << mesh_index << ", transformation " << trafo_index << ", height " << z
                );
                for (const size_t grain_size :
                     {size_t(1), size_t(2), size_t(3), size_t(7), size_t(64)})
                {
                    INFO("grain size " << grain_size);
                    CHECK(its_convex_hull_2d_above_in_ranges(its, trafo, z, grain_size) == exact);
                }
                CHECK(its_convex_hull_2d_above(its, trafo, z) == exact);
            }
        }
    }
    // The cases are not trivial.
    CHECK(non_empty > 1000);
}

TEST_CASE(
    "Hull of an object keeps a part with a single point above the bed",
    "[algorithms][convex_hull]"
)
{
    Domain::Model model;
    Domain::ModelObject& object = *model.add_object();
    Biz::Algorithms::ModelObject::
        add_volume(&object, Biz::Algorithms::TriangleMesh::make_cube(10., 10., 10.));
    // A pyramid sunk below the bed, touching it with its apex only.
    indexed_triangle_set pyramid;
    pyramid.vertices = {
        {40.f, -10.f, -10.f},
        {60.f, -10.f, -10.f},
        {60.f, 10.f, -10.f},
        {40.f, 10.f, -10.f},
        {50.f, 0.f, 0.f}
    };
    pyramid.indices = {{0, 2, 1}, {0, 3, 2}, {0, 1, 4}, {1, 2, 4}, {2, 3, 4}, {3, 0, 4}};
    Biz::Algorithms::ModelObject::
        add_volume(&object, Biz::Algorithms::TriangleMesh::construct(pyramid));
    REQUIRE(object.volumes.size() == 2);

    const Polygon hull =
        Biz::Algorithms::ModelObject::convex_hull_2d(object, Transform3d::Identity());
    CHECK(has_point_near(hull, Vec2d{50., 0.}, 0.001));
    CHECK(hull.points.size() == 4);
}

TEST_CASE(
    "Hull above a height of collinear points is their segment with any split",
    "[algorithms][convex_hull]"
)
{
    Transform3f translation = Transform3f::Identity();
    translation.pretranslate(Vec3f{12.5f, -3.25f, 0.f});
    // 2 to 600 triangles: one range or several.
    for (const int columns : {1, 2, 3, 300}) {
        INFO("columns " << columns);
        const indexed_triangle_set its = vertical_sheet(columns);
        for (const Transform3f& trafo : {Transform3f(Transform3f::Identity()), translation}) {
            for (const float z : {0.f, 2.5f, 5.f, 10.f}) {
                INFO("height " << z);
                // All points above the height lie on one line: from 3 distinct ones, their hull is
                // the segment of the extreme points. A single column has only its 2 corners at the
                // bottom and at the top; between them, its diagonal crosses the height at a third
                // point.
                const Polygon exact   = exact_hull_above(its, trafo, z);
                const bool two_points = columns == 1 && (z == 0.f || z == 10.f);
                CHECK(exact.points.size() == (two_points ? 0 : 2));
                for (const size_t grain_size :
                     {size_t(0), size_t(1), size_t(2), size_t(3), size_t(7), size_t(64)})
                {
                    INFO("grain size " << grain_size);
                    CHECK(its_convex_hull_2d_above_in_ranges(its, trafo, z, grain_size) == exact);
                }
                CHECK(its_convex_hull_2d_above(its, trafo, z) == exact);
            }
        }
    }
}

TEST_CASE(
    "Hull of an object of identical collinear parts is their segment",
    "[algorithms][convex_hull]"
)
{
    // Each part gives the segment from (10, 0) to (10, 2); the two segments together have only two
    // distinct points, so the object keeps the points of the parts.
    Domain::Model model;
    Domain::ModelObject& object = *model.add_object();
    for (int i = 0; i < 2; ++i) {
        Biz::Algorithms::ModelObject::
            add_volume(&object, Biz::Algorithms::TriangleMesh::construct(vertical_sheet(2)));
    }
    REQUIRE(object.volumes.size() == 2);

    const Polygon hull =
        Biz::Algorithms::ModelObject::convex_hull_2d(object, Transform3d::Identity());
    CHECK(hull.points.size() == 2);
    CHECK(has_point_near(hull, Vec2d{10., 0.}, 0.001));
    CHECK(has_point_near(hull, Vec2d{10., 2.}, 0.001));
}

TEST_CASE(
    "Hull above a height with the production split keeps the points of a rim",
    "[algorithms][convex_hull]"
)
{
    // 1800 triangles: the production split has several ranges, none of them degenerate at the rim
    // (each covers 21 or more segments of the ring). The cases of the hook with 1, 2 and 3 triangles
    // per range make degenerate ranges there: at the height of the rim most of them have fewer than
    // 3 distinct points.
    const indexed_triangle_set its = rim_ring(300);
    REQUIRE(its.indices.size() == 1800);
    Transform3d rotation = Transform3d::Identity();
    rotation.rotate(Eigen::AngleAxisd(0.3, Vec3d::UnitZ()));
    for (const Transform3f& trafo :
         {Transform3f(Transform3f::Identity()), Transform3f(rotation.cast<float>())})
    {
        for (const float z : {0.f, 13.3f, 39.9f, 40.f}) {
            INFO("height " << z);
            const Polygon exact = exact_hull_above(its, trafo, z);
            REQUIRE(exact.points.size() >= 3);
            // Repeated, as the production split is not deterministic.
            for (int i = 0; i < 20; ++i) {
                CHECK(its_convex_hull_2d_above(its, trafo, z) == exact);
            }
            for (const size_t grain_size : {size_t(1), size_t(2), size_t(3), size_t(64)}) {
                INFO("grain size " << grain_size);
                CHECK(its_convex_hull_2d_above_in_ranges(its, trafo, z, grain_size) == exact);
            }
        }
    }
}
