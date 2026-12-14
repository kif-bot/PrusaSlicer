#include <libslic3r/Point.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <catch2/catch_approx.hpp>
#include <libslic3r/GCode/SeamGeometry.hpp>
#include <libslic3r/Geometry.hpp>
#include <libslic3r/Layer.hpp>
#include <libslic3r/Print.hpp>
#include <Slic3r/Biz/Algorithms/TriangleMesh.hpp>

#include <map>
#include <random>
#include <set>

#include "test_data.hpp"

using namespace Slic3r;
using namespace Catch;

TEST_CASE("Lists mapping", "[Seams][SeamGeometry]") {
    // clang-format off
    std::vector<std::vector<int>> list_of_lists{
        {},
        {7, 2, 3},
        {9, 6, 3, 6, 7},
        {1, 1, 3},
        {1},
        {3},
        {1},
        {},
        {3}
    };
    // clang-format on

    std::vector<std::size_t> sizes;
    sizes.reserve(list_of_lists.size());
    for (const std::vector<int> &list : list_of_lists) {
        sizes.push_back(list.size());
    }

    const auto [mapping, bucket_cout]{Seams::Geometry::get_mapping(
        sizes,
        [&](const std::size_t layer_index,
            const std::size_t item_index) -> Seams::Geometry::MappingOperatorResult {
            unsigned max_diff{0};
            std::optional<std::size_t> index;
            const std::vector<int> &layer{list_of_lists[layer_index]};
            const std::vector<int> &next_layer{list_of_lists[layer_index + 1]};
            for (std::size_t i{0}; i < next_layer.size(); ++i) {
                const long diff{std::abs(next_layer[i] - layer[item_index])};
                if (diff > max_diff) {
                    max_diff = diff;
                    index = i;
                }
            }
            if (!index) {
                return std::nullopt;
            }
            return std::pair{*index, static_cast<double>(max_diff)};
        }
    )};

    // clang-format off
    CHECK(mapping == std::vector<std::vector<std::size_t>>{
        {},
        {0, 1, 2},
        {1, 3, 0, 4, 5},
        {1, 6, 7},
        {7},
        {7},
        {7},
        {},
        {8}
    });
    // clang-format on
}

TEST_CASE("Vertex angle calculation counterclockwise", "[Seams][SeamGeometry]") {
    std::vector<Vec2d> points{Vec2d{0, 0}, Vec2d{1, 0}, Vec2d{1, 1}, Vec2d{0, 1}};
    std::vector<double> angles{Seams::Geometry::get_vertex_angles(points, 0.1)};

    CHECK(angles.size() == 4);
    for (const double angle : angles) {
        CHECK(angle == Approx(-M_PI / 2));
    }
}

TEST_CASE("Vertex angle calculation clockwise", "[Seams][SeamGeometry]") {
    std::vector<Vec2d> points = {Vec2d{0, 0}, Vec2d{0, 1}, Vec2d{1, 1}, Vec2d{1, 0}};
    std::vector<double> angles = Seams::Geometry::get_vertex_angles(points, 0.1);

    CHECK(angles.size() == 4);
    for (const double angle : angles) {
        CHECK(angle == Approx(M_PI / 2));
    }
}

TEST_CASE("Vertex angle calculation small convex", "[Seams][SeamGeometry]") {
    std::vector<Vec2d> points = {Vec2d{0, 0}, Vec2d{-0.01, 1}, Vec2d{0, 2}, Vec2d{-2, 1}};
    std::vector<double> angles = Seams::Geometry::get_vertex_angles(points, 0.1);

    CHECK(angles.size() == 4);
    CHECK(angles[1] > 0);
    CHECK(angles[1] < 0.02);
}

TEST_CASE("Vertex angle calculation small concave", "[Seams][SeamGeometry]") {
    std::vector<Vec2d> points = {Vec2d{0, 0}, Vec2d{0.01, 1}, Vec2d{0, 2}, Vec2d{-2, 1}};
    std::vector<double> angles = Seams::Geometry::get_vertex_angles(points, 0.1);

    CHECK(angles.size() == 4);
    CHECK(angles[1] < 0);
    CHECK(angles[1] > -0.02);
}

TEST_CASE("Vertex angle is rotation agnostic", "[Seams][SeamGeometry]") {
    std::vector<Vec2d> points = {Vec2d{0, 0}, Vec2d{0.01, 1}, Vec2d{0, 2}, Vec2d{-2, 1}};
    std::vector<double> angles = Seams::Geometry::get_vertex_angles(points, 0.1);

    Points polygon_points;
    using std::transform, std::back_inserter;
    transform(points.begin(), points.end(), back_inserter(polygon_points), [](const Vec2d &point) {
        return scaled(point);
    });
    Polygon polygon{polygon_points};
    polygon.rotate(M_PI - Slic3r::deg2rad(10.0));

    std::vector<Vec2d> rotated_points;
    using std::transform, std::back_inserter;
    transform(
        polygon.points.begin(), polygon.points.end(), back_inserter(rotated_points),
        [](const Point &point) { return unscaled(point); }
    );

    std::vector<double> rotated_angles = Seams::Geometry::get_vertex_angles(points, 0.1);
    CHECK(rotated_angles[1] == Approx(angles[1]));
}

namespace {

Polygon rectangle(const Vec2d &min, const Vec2d &size) {
    return Polygon{
        Point{scaled(min)}, Point{scaled(Vec2d{min.x() + size.x(), min.y()})},
        Point{scaled(Vec2d{min + size})}, Point{scaled(Vec2d{min.x(), min.y() + size.y()})}};
}

BoundingBox bounding_box(const Vec2d &min, const Vec2d &size) {
    return BoundingBox{Point{scaled(min)}, Point{scaled(Vec2d{min + size})}};
}

// A plate of the given number of square cells, each with a square hole: one island with
// cells * cells holes on every layer.
Domain::TriangleMesh perforated_plate(const int cells, const double hole, const double bar, const double height) {
    const double pitch{hole + bar};
    const double side{cells * pitch + bar};
    indexed_triangle_set its;
    const auto add_box{[&](const Vec3d &origin, const Vec3d &size) {
        indexed_triangle_set box{Biz::Algorithms::TriangleMesh::its_make_cube(size.x(), size.y(), size.z())};
        for (stl_vertex &vertex : box.vertices) {
            vertex += origin.cast<float>();
        }
        Domain::its_merge(its, std::move(box));
    }};
    for (int i{0}; i <= cells; ++i) {
        add_box(Vec3d{i * pitch, 0.0, 0.0}, Vec3d{bar, side, height});
        add_box(Vec3d{0.0, i * pitch, 0.0}, Vec3d{side, bar, height});
    }
    return Domain::TriangleMesh{std::move(its)};
}

} // namespace

TEST_CASE("Island boundary picks the box the linear search picks", "[Seams][SeamGeometry]") {
    std::mt19937 generator{284};
    std::uniform_real_distribution<double> coordinate{-50.0, 50.0};
    std::uniform_real_distribution<double> extent{0.1, 10.0};
    const auto random_box_corner{[&]() { return Vec2d{coordinate(generator), coordinate(generator)}; }};
    const auto random_size{[&]() { return Vec2d{extent(generator), extent(generator)}; }};

    ExPolygon boundary;
    boundary.contour = rectangle(Vec2d{-60.0, -60.0}, Vec2d{120.0, 120.0});
    // A regular grid of holes, as in a perforated plate.
    for (int i{0}; i < 20; ++i) {
        for (int j{0}; j < 20; ++j) {
            boundary.holes.push_back(rectangle(Vec2d{-50.0 + 5.0 * i, -50.0 + 5.0 * j}, Vec2d{3.0, 3.0}));
        }
    }
    // Random holes, and holes with the same bounding box, so that equally distant boxes exist.
    for (int i{0}; i < 200; ++i) {
        boundary.holes.push_back(rectangle(random_box_corner(), random_size()));
    }
    for (int i{0}; i < 50; ++i) {
        const Polygon duplicate{boundary.holes[i * 7]};
        boundary.holes.push_back(duplicate);
    }

    const Seams::Geometry::IslandBoundary island{boundary};
    const BoundingBoxes &boxes{island.bounding_boxes()};
    REQUIRE(boxes.size() == boundary.holes.size() + 1);

    std::vector<BoundingBox> queries;
    for (int i{0}; i < 2000; ++i) {
        queries.push_back(bounding_box(random_box_corner(), random_size()));
    }
    for (const BoundingBox &box : boxes) {
        // The box itself, and a box between it and the next grid cell.
        queries.push_back(box);
        const Point shift{scaled(Vec2d{2.5, 0.0})};
        queries.push_back(BoundingBox{Point{box.min + shift}, Point{box.max + shift}});
    }
    // Far away from every box.
    queries.push_back(bounding_box(Vec2d{500.0, -700.0}, Vec2d{1.0, 1.0}));

    std::size_t mismatches{0};
    std::size_t ties{0};
    for (const BoundingBox &query : queries) {
        const auto [expected_index, expected_distance]{Seams::Geometry::pick_closest_bounding_box(query, boxes)};
        const auto [index, distance]{island.pick_closest_bounding_box(query)};
        if (index != expected_index || distance != expected_distance) {
            ++mismatches;
        }
        for (std::size_t i{expected_index + 1}; i < boxes.size(); ++i) {
            if (Seams::Geometry::bounding_box_distance(boxes[i], query) == expected_distance) {
                ++ties;
                break;
            }
        }
    }
    CHECK(mismatches == 0);
    // The duplicated holes make equally distant boxes, so the order of the choice is checked too.
    CHECK(ties > 0);
}

TEST_CASE("External perimeters of an island share its boundary boxes", "[Seams][SeamGeometry]") {
    constexpr int cells{8};
    Print print;
    Test::TestConfig config;
    config.print.items.opt("perimeters").set(1);
    Test::init_and_process_print({perforated_plate(cells, 4.0, 2.0, 1.0)}, print, config);

    const PrintObject &print_object{*print.objects().front()};
    const std::vector<Seams::Geometry::Extrusions> extrusions{
        Seams::Geometry::get_extrusions(print_object.layers())};
    REQUIRE(extrusions.size() == print_object.layers().size());

    std::size_t checked_layers{0};
    for (std::size_t layer_index{0}; layer_index < extrusions.size(); ++layer_index) {
        const Seams::Geometry::Extrusions &layer{extrusions[layer_index]};
        std::map<const ExPolygon *, std::set<const Seams::Geometry::IslandBoundary *>> islands_by_boundary;
        std::map<const Seams::Geometry::IslandBoundary *, std::size_t> perimeters_per_island;
        for (const Seams::Geometry::Extrusion &extrusion : layer) {
            REQUIRE(extrusion.island != nullptr);
            islands_by_boundary[&extrusion.island->boundary].insert(extrusion.island.get());
            ++perimeters_per_island[extrusion.island.get()];
        }
        for (const auto &[boundary, islands] : islands_by_boundary) {
            // One object per island, not one per perimeter.
            CHECK(islands.size() == 1);
            const Seams::Geometry::IslandBoundary &island{**islands.begin()};
            CHECK(island.bounding_boxes().size() == boundary->holes.size() + 1);
            if (boundary->holes.size() == cells * cells) {
                // The contour and every hole have an external perimeter.
                CHECK(perimeters_per_island[&island] == cells * cells + 1);
                ++checked_layers;
            }
        }

        // The projection picks the same boundary as the linear search over all boxes.
        const Seams::Geometry::BoundedPolygons projected{
            Seams::Geometry::project_to_geometry(layer, 5.0)};
        REQUIRE(projected.size() == layer.size());
        for (std::size_t i{0}; i < layer.size(); ++i) {
            const Seams::Geometry::IslandBoundary &island{*layer[i].island};
            const auto [index, distance]{Seams::Geometry::pick_closest_bounding_box(
                layer[i].bounding_box, island.bounding_boxes())};
            if (distance <= 5.0) {
                const Polygon &expected{index == 0 ? island.boundary.contour : island.boundary.holes[index - 1]};
                CHECK(projected[i].polygon == expected);
                CHECK(projected[i].is_hole == (index != 0));
            }
        }
    }
    CHECK(checked_layers == extrusions.size());
}

TEST_CASE("Island boundary picks the box the linear search picks at the threshold", "[Seams][SeamGeometry]") {
    using Seams::Geometry::IslandBoundary;
    std::mt19937 generator{17};
    std::uniform_real_distribution<double> coordinate{-20.0, 20.0};
    std::uniform_real_distribution<double> extent{0.0, 5.0};

    // One box less than, equal to and one more than the size from which the tree is used.
    const std::size_t limit{IslandBoundary::linear_search_limit};
    for (const std::size_t box_count : {limit - 1, limit, limit + 1, limit + 2}) {
        ExPolygon boundary;
        boundary.contour = rectangle(Vec2d{-30.0, -30.0}, Vec2d{60.0, 60.0});
        for (std::size_t i{0}; boundary.holes.size() + 1 < box_count; ++i) {
            const Vec2d min{coordinate(generator), coordinate(generator)};
            switch (i % 4) {
            // Thin boxes: zero width, zero height, a point.
            case 0: boundary.holes.push_back(rectangle(min, Vec2d{0.0, extent(generator)})); break;
            case 1: boundary.holes.push_back(rectangle(min, Vec2d{extent(generator), 0.0})); break;
            case 2: boundary.holes.push_back(rectangle(min, Vec2d{0.0, 0.0})); break;
            default: boundary.holes.push_back(rectangle(min, Vec2d{extent(generator), extent(generator)}));
            }
        }
        // A loose bound, away from the random boxes: the box with the nearest minimum corner is
        // huge, the best box is not.
        if (box_count > 2) {
            boundary.holes.back() = rectangle(Vec2d{100.0, 100.0}, Vec2d{25.0, 25.0});
            boundary.holes.front() = rectangle(Vec2d{100.5, 100.5}, Vec2d{1.0, 1.0});
        }
        const IslandBoundary island{boundary};
        REQUIRE(island.bounding_boxes().size() == box_count);

        std::vector<BoundingBox> queries{bounding_box(Vec2d{100.0, 100.0}, Vec2d{1.5, 1.5})};
        for (int i{0}; i < 500; ++i) {
            queries.push_back(bounding_box(Vec2d{coordinate(generator), coordinate(generator)}, Vec2d{extent(generator), extent(generator)}));
        }
        for (const BoundingBox &box : island.bounding_boxes()) {
            queries.push_back(box);
        }
        for (const BoundingBox &query : queries) {
            const auto expected{Seams::Geometry::pick_closest_bounding_box(query, island.bounding_boxes())};
            CHECK(island.pick_closest_bounding_box(query) == expected);
        }
        if (box_count > 2) {
            // The small box wins although the huge one has the nearer minimum corner.
            CHECK(island.pick_closest_bounding_box(queries.front()).first == 1);
        }
    }
}
