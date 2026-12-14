#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/GCode/SeamPerimeters.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Point.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <libslic3r/GCode/SeamGeometry.hpp>
#include <libslic3r/GCode/SeamPlacer.hpp>
#include <libslic3r/Geometry.hpp>
#include <libslic3r/Print.hpp>
#include <Slic3r/Biz/Algorithms/ModelObject.hpp>
#include <Slic3r/Biz/Algorithms/TriangleMesh.hpp>
#include <Slic3r/Biz/Algorithms/TriangleSelector.hpp>
#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>
#include <Slic3r/Domain/ConfigBoxesFDM.hpp>
#include <Slic3r/Domain/TriangleMesh.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "test_data.hpp"

using namespace Slic3r;
using namespace Slic3r::Seams;
using namespace  Catch;

constexpr bool debug_files{false};


TEST_CASE("Oversample painted", "[Seams][SeamPerimeters]") {
    Perimeters::PerimeterPoints square(4);
    square[0].position = Vec2d{0.0, 0.0};
    square[1].position = Vec2d{1.0, 0.0};
    square[2].position = Vec2d{1.0, 1.0};
    square[3].position = Vec2d{0.0, 1.0};

    auto is_painted{[](const Vec3f &position, float radius) {
        return (position - Vec3f{0.5, 0.0, 1.0}).norm() < radius;
    }};
    Perimeters::PerimeterPoints points{Perimeters::Impl::oversample_painted(
        square, is_painted, 1.0, 0.2
    )};

    REQUIRE(points.size() == 8);
    CHECK((points[1].position - Vec2d{0.2, 0.0}).norm() == Approx(0.0));

    points = Perimeters::Impl::oversample_painted(
        square, is_painted, 1.0, 0.199
    );
    CHECK(points.size() == 9);
}

TEST_CASE("Remove redundant points", "[Seams][SeamPerimeters]") {
    using Perimeters::PointType;
    using Perimeters::PointClassification;

    Perimeters::PerimeterPoints points(9);
    points[0].position = Vec2d{0.0, 0.0};
    points[0].type = PointType::common;
    points[1].position = Vec2d{1.0, 0.0};
    points[1].type = PointType::enforcer; // Should keep
    points[2].position = Vec2d{2.0, 0.0};
    points[2].type = PointType::enforcer; // Should keep
    points[3].position = Vec2d{3.0, 0.0};
    points[3].type = PointType::blocker;
    points[4].position = Vec2d{3.0, 1.0};
    points[4].type = PointType::blocker; // Should remove
    points[5].position = Vec2d{3.0, 1.1};
    points[5].type = PointType::blocker;
    points[6].position = Vec2d{3.0, 1.2};
    points[6].type = PointType::blocker;
    points[6].classification = PointClassification::overhang; // Should keep
    points[7].position = Vec2d{3.0, 2.0};
    points[7].type = PointType::blocker;
    points[8].position = Vec2d{0.0, 2.0};
    points[8].type = PointType::common;

    Perimeters::PerimeterPoints result{
        Perimeters::Impl::remove_redundant_points(points, 0.1)};

    REQUIRE(result.size() == 8);
    CHECK((result[3].position - Vec2d{3.0, 0.0}).norm() == Approx(0.0));
    CHECK((result[4].position - Vec2d{3.0, 1.1}).norm() == Approx(0.0));
    CHECK(result[3].type == PointType::blocker);
    CHECK(result[4].type == PointType::blocker);
}

TEST_CASE("Perimeter constructs KD trees", "[Seams][SeamPerimeters]") {
    using Perimeters::PointType;
    using Perimeters::PointClassification;
    using Perimeters::AngleType;

    std::vector<Vec2d> positions{Vec2d{0.0, 0.0}, Vec2d{1.0, 0.0}, Vec2d{1.0, 1.0}, Vec2d{0.0, 1.0}};
    std::vector<double> angles(4, -M_PI / 2.0);
    std::vector<PointType>
        point_types{PointType::enforcer, PointType::blocker, PointType::common, PointType::common};
    std::vector<PointClassification> point_classifications{
        PointClassification::overhang, PointClassification::embedded, PointClassification::embedded,
        PointClassification::common};
    std::vector<AngleType>
        angle_types{AngleType::convex, AngleType::concave, AngleType::smooth, AngleType::smooth};
    Perimeters::Perimeter perimeter{
        3.0,
        2,
        false,
        std::move(positions),
        std::move(angles),
        std::move(point_types),
        std::move(point_classifications),
        std::move(angle_types)};

    CHECK(perimeter.enforced_points.overhanging_points);
    CHECK(perimeter.blocked_points.embedded_points);
    CHECK(perimeter.common_points.common_points);
    CHECK(perimeter.common_points.embedded_points);
}

constexpr const char *to_string(Perimeters::PointType point_type) {
    using Perimeters::PointType;

    switch (point_type) {
    case PointType::enforcer: return "enforcer";
    case PointType::blocker: return "blocker";
    case PointType::common: return "common";
    }
    throw std::runtime_error("Unreachable");
}

constexpr const char *to_string(Perimeters::PointClassification point_classification) {
    using Perimeters::PointClassification;

    switch (point_classification) {
    case PointClassification::embedded: return "embedded";
    case PointClassification::overhang: return "overhang";
    case PointClassification::common: return "common";
    }
    throw std::runtime_error("Unreachable");
}

constexpr const char *to_string(Perimeters::AngleType angle_type) {
    using Perimeters::AngleType;

    switch (angle_type) {
    case AngleType::convex: return "convex";
    case AngleType::concave: return "concave";
    case AngleType::smooth: return "smooth";
    }
    throw std::runtime_error("Unreachable");
}

void serialize_shells(std::ostream &output, const Shells::Shells<> &shells) {
    output << "x,y,z,point_type,point_classification,angle_type,layer_index,"
              "point_index,distance,distance_to_previous,is_degenerate,shell_index"
           << std::endl;

    for (std::size_t shell_index{0}; shell_index < shells.size(); ++shell_index) {
        const Shells::Shell<> &shell{shells[shell_index]};
        for (std::size_t perimeter_index{0}; perimeter_index < shell.size(); ++perimeter_index) {
            const Shells::Slice<> &slice{shell[perimeter_index]};
            const Perimeters::Perimeter &perimeter{slice.boundary};
            const std::vector<Vec2d> &points{perimeter.positions};

            double total_distance{0.0};
            for (std::size_t point_index{0}; point_index < perimeter.point_types.size(); ++point_index) {
                const Vec3d point{to_3d(points[point_index], perimeter.slice_z)};
                const Perimeters::PointType point_type{perimeter.point_types[point_index]};
                const Perimeters::PointClassification point_classification{
                    perimeter.point_classifications[point_index]};
                const Perimeters::AngleType angle_type{perimeter.angle_types[point_index]};
                const std::size_t layer_index{slice.layer_index};
                const std::size_t previous_index{point_index == 0 ? points.size() - 1 : point_index - 1};
                const double distance_to_previous{(points[point_index] - points[previous_index]).norm()};
                total_distance += point_index == 0 ? 0.0 : distance_to_previous;
                const double distance{total_distance};
                const bool is_degenerate{perimeter.is_degenerate};

                // clang-format off
                    output
                        << point.x() << ","
                        << point.y() << ","
                        << point.z() << ","
                        << to_string(point_type) << ","
                        << to_string(point_classification) << ","
                        << to_string(angle_type) << ","
                        << layer_index << ","
                        << point_index << ","
                        << distance << ","
                        << distance_to_previous << ","
                        << is_degenerate << ","
                        << shell_index << std::endl;
                // clang-format on
            }
        }
    }
}

TEST_CASE_METHOD(Test::SeamsFixture, "Create perimeters", "[Seams][SeamPerimeters][Integration]") {
    Seams::Perimeters::LayerPerimeters perimeters{
        Seams::Perimeters::create_perimeters(projected, layer_infos, painting, params.perimeter)};

    Seams::Shells::Shells<> shells{
        Seams::Shells::create_shells(std::move(perimeters), params.max_distance)};

    if constexpr (debug_files) {
        std::ofstream csv{"perimeters.csv"};
        serialize_shells(csv, shells);
    }
}

using Dir = Seams::Geometry::Direction1D;

Perimeters::Perimeter get_perimeter(){
    Perimeters::Perimeter perimeter;
    perimeter.positions = {
        Vec2d{0.0, 0.0},
        Vec2d{1.0, 0.0},
        Vec2d{1.0, 1.0},
        Vec2d{0.0, 1.0}
    };
    return perimeter;
}

TEST_CASE("Offset along perimeter forward", "[Seams][SeamPerimeters]") {
    const std::optional<Perimeters::PointOnPerimeter> result{Perimeters::offset_along_perimeter(
        {0, 1, {0.5, 0.0}}, get_perimeter(), 3.9, Dir::forward,
        [](const Perimeters::Perimeter &, const std::size_t) { return false; }
    )};
    REQUIRE(result);
    const auto &[previous_index, next_index, point] = *result;
    CHECK((scaled(point) - scaled(Vec2d{0.4, 0.0})).norm() < scaled(EPSILON));
    CHECK(previous_index == 0);
    CHECK(next_index == 1);
}

TEST_CASE("Offset along perimeter backward", "[Seams][SeamPerimeters]") {
    const std::optional<Perimeters::PointOnPerimeter> result{Perimeters::offset_along_perimeter(
        {1, 2, {1.0, 0.5}}, get_perimeter(), 1.8, Dir::backward,
        [](const Perimeters::Perimeter &, const std::size_t) { return false; }
    )};
    REQUIRE(result);
    const auto &[previous_index, next_index, point] = *result;
    CHECK((scaled(point) - scaled(Vec2d{0.0, 0.3})).norm() < scaled(EPSILON));
    CHECK(previous_index == 3);
    CHECK(next_index == 0);
}

TEST_CASE("Offset along perimeter forward respects stop condition", "[Seams][SeamPerimeters]") {
    Perimeters::Perimeter perimeter{get_perimeter()};
    perimeter.point_types = std::vector<Perimeters::PointType>(perimeter.positions.size(), Perimeters::PointType::common);
    perimeter.point_types[2] = Perimeters::PointType::blocker;
    const std::optional<Perimeters::PointOnPerimeter> result{Perimeters::offset_along_perimeter(
        {0, 1, {0.5, 0.0}}, perimeter, 3.9, Dir::forward,
        [](const Perimeters::Perimeter &perimeter, const std::size_t index) {
            return perimeter.point_types[index] == Perimeters::PointType::blocker;
        }
    )};
    REQUIRE(result);
    const auto &[previous_index, next_index, point] = *result;
    CHECK((scaled(point) - scaled(Vec2d{1.0, 0.0})).norm() < scaled(EPSILON));
    CHECK(previous_index == 1);
    CHECK(next_index == 1);
}

namespace {

Perimeters::PerimeterParams perimeter_params()
{
    // The values of Seams::Placer::get_params().
    Perimeters::PerimeterParams params;
    params.oversampling_max_distance = 0.2;
    params.embedding_threshold       = 0.5;
    params.overhang_threshold        = Slic3r::deg2rad(55.0);
    params.convex_threshold          = Slic3r::deg2rad(10.0);
    params.concave_threshold         = Slic3r::deg2rad(15.0);
    params.painting_radius           = 0.05;
    params.simplification_epsilon    = 0.001;
    params.smooth_angle_arm_length   = 0.5;
    params.sharp_angle_arm_length    = 0.25;
    return params;
}

// Perimeter::create() of the outline given in mm, sliced with the given compensations.
Perimeters::Perimeter create_perimeter(
    const std::vector<Vec2d>& outline,
    const double elephant_foot_compensation,
    const double xy_size_compensation
)
{
    const Polygon polygon{Seams::Geometry::scaled(outline)};
    Linesf lines;
    for (std::size_t i{0}; i < outline.size(); ++i) {
        lines.emplace_back(outline[i], outline[(i + 1) % outline.size()]);
    }
    const Perimeters::LayerInfo layer_info{
        Biz::Algorithms::AABBTreeLines::LinesDistancer<Linef>{std::move(lines)},
        std::nullopt,
        0,
        0.2,
        0.2,
        elephant_foot_compensation,
        xy_size_compensation
    };
    const Seams::ModelInfo::Painting painting{Transform3d::Identity(), {}};
    return Perimeters::Perimeter::create(polygon, {}, painting, layer_info, perimeter_params());
}

std::pair<Vec2d, Vec2d> bounding_box(const std::vector<Vec2d>& positions)
{
    Vec2d min{Vec2d::Constant(std::numeric_limits<double>::max())};
    Vec2d max{Vec2d::Constant(std::numeric_limits<double>::lowest())};
    for (const Vec2d& position : positions) {
        min = min.cwiseMin(position);
        max = max.cwiseMax(position);
    }
    return {min, max};
}

} // namespace

TEST_CASE("Perimeter undoes the XY size compensation", "[Seams][SeamPerimeters]")
{
    // A 5 mm square as sliced: grown by the XY size compensation, shrunk by the elephant foot.
    // The perimeter is built on the model surface, so it moves back by both.
    const double elephant_foot_compensation{GENERATE(0.0, 0.2)};
    const double xy_size_compensation{GENERATE(0.15, -0.1)};
    INFO("elefant_foot_compensation " << elephant_foot_compensation);
    INFO("xy_size_compensation " << xy_size_compensation);
    const double grow{elephant_foot_compensation - xy_size_compensation};

    std::vector<Vec2d> square{{0.0, 0.0}, {5.0, 0.0}, {5.0, 5.0}, {0.0, 5.0}};
    SECTION("contour")
    {
        const auto [min, max]{bounding_box(
            create_perimeter(square, elephant_foot_compensation, xy_size_compensation).positions
        )};
        CHECK(min.x() == Approx(-grow).margin(1e-3));
        CHECK(max.x() == Approx(5.0 + grow).margin(1e-3));
    }
    SECTION("hole")
    {
        // A hole is clockwise; the material around it grows, so the hole shrinks.
        std::reverse(square.begin(), square.end());
        const Perimeters::Perimeter perimeter{
            create_perimeter(square, elephant_foot_compensation, xy_size_compensation)
        };
        CHECK(perimeter.is_hole);
        const auto [min, max]{bounding_box(perimeter.positions)};
        CHECK(min.x() == Approx(grow).margin(1e-3));
        CHECK(max.x() == Approx(5.0 - grow).margin(1e-3));
    }
}

TEST_CASE("Perimeter keeps a loop that the XY size compensation fused", "[Seams][SeamPerimeters]")
{
    // Two 5 mm squares 1 mm apart, fused into one loop by a 0.2 mm neck. Undoing a 0.15 mm
    // compensation splits them again; the perimeter has to follow the whole loop, not one part.
    const std::vector<Vec2d> fused{
        {0.0, 0.0},
        {5.0, 0.0},
        {5.0, 2.4},
        {6.0, 2.4},
        {6.0, 0.0},
        {11.0, 0.0},
        {11.0, 5.0},
        {6.0, 5.0},
        {6.0, 2.6},
        {5.0, 2.6},
        {5.0, 5.0},
        {0.0, 5.0}
    };
    const auto [min, max]{bounding_box(create_perimeter(fused, 0.0, 0.15).positions)};
    CHECK(min.x() < 1.0);
    CHECK(max.x() > 10.0);
}

namespace {

struct LoopStart
{
    double angle{}; // Degrees around the centre of all external perimeters, 0 is +X.
    double radius{}; // Distance from that centre.
};

// Start points of the external perimeter loops in the G-code.
std::vector<LoopStart> external_perimeter_starts(const std::string& gcode)
{
    using Biz::GCodeReader::GCodeReader;
    std::vector<Vec2d> starts;
    Vec2d bb_min{Vec2d::Constant(std::numeric_limits<double>::max())};
    Vec2d bb_max{Vec2d::Constant(std::numeric_limits<double>::lowest())};
    std::string role;
    bool in_loop{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment{line.comment()}; comment.starts_with("TYPE:")) {
                role = std::string{comment.substr(5)};
                return;
            }
            const bool extruding{line.extruding(self) && line.dist_XY(self) > 0};
            if (extruding && role == "External perimeter") {
                const Vec2d to{line.new_X(self), line.new_Y(self)};
                bb_min = bb_min.cwiseMin(to);
                bb_max = bb_max.cwiseMax(to);
                if (!in_loop) {
                    starts.emplace_back(self.x(), self.y());
                }
                in_loop = true;
            } else if (line.dist_XY(self) > 0 || extruding) {
                in_loop = false;
            }
        }
    );
    const Vec2d centre{(bb_min + bb_max) / 2.0};
    std::vector<LoopStart> result;
    for (const Vec2d& start : starts) {
        const Vec2d offset{start - centre};
        result.push_back(
            {std::atan2(offset.y(), offset.x()) * 180.0 / std::numbers::pi, offset.norm()}
        );
    }
    return result;
}

// Angle from the direction to the angle, in degrees, -180 to 180.
double angle_from(const double angle, const double direction)
{
    return std::remainder(angle - direction, 360.0);
}

// Slices the mesh with a seam enforcer painted on the side facets that lie in the given direction
// (in degrees, within 7°) and closer to the centre than max_radius.
std::vector<LoopStart> slice_painted(
    const indexed_triangle_set& its,
    const double direction,
    const float max_radius,
    const double elephant_foot_compensation,
    const double xy_size_compensation
)
{
    Test::TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(1);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.print.items.opt("seam_position").set(Domain::SeamPosition::spAligned);
    config.print.items.opt("elefant_foot_compensation").set(elephant_foot_compensation);
    config.print.items.opt("xy_size_compensation").set(xy_size_compensation);

    Print print;
    Domain::Model model;
    Domain::ModelObject* object{model.add_object()};
    object->name += "object.stl";
    Domain::ModelVolume& volume{*Biz::Algorithms::ModelObject::add_volume(
        object,
        Domain::TriangleMesh{indexed_triangle_set{its}}
    )};
    const indexed_triangle_set& volume_its{volume.mesh().its};
    Biz::Algorithms::TriangleSelector selector{volume.mesh()};
    int painted{0};
    for (std::size_t facet{0}; facet < volume_its.indices.size(); ++facet) {
        const Vec3f& a{volume_its.vertices[volume_its.indices[facet][0]]};
        const Vec3f& b{volume_its.vertices[volume_its.indices[facet][1]]};
        const Vec3f& c{volume_its.vertices[volume_its.indices[facet][2]]};
        const Vec3f normal{(b - a).cross(c - a).normalized()};
        const Vec3f centroid{(a + b + c) / 3.0f};
        const double centroid_angle{
            std::atan2(centroid.y(), centroid.x()) * 180.0 / std::numbers::pi
        };
        if (std::abs(normal.z()) < 0.1f
            && centroid.head<2>().norm() < max_radius
            && std::abs(angle_from(centroid_angle, direction)) < 7.0)
        {
            selector.set_facet(int(facet), Domain::TriangleSelector::TriangleStateType::ENFORCER);
            ++painted;
        }
    }
    REQUIRE(painted > 0);
    volume.seam_facets.set_data(selector.serialize());
    object->add_instance();
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    return external_perimeter_starts(Test::gcode(print));
}

// Counts the starts closer to the centre than max_radius that are more than 10° off the
// painted strip in the given direction.
int count_off_paint(
    const std::vector<LoopStart>& starts,
    const double direction,
    const double max_radius,
    int& count
)
{
    count = 0;
    int off_paint{0};
    double worst{0.0};
    for (const LoopStart& start : starts) {
        if (start.radius > max_radius) {
            continue;
        }
        ++count;
        const double off{std::abs(angle_from(start.angle, direction))};
        worst = std::max(worst, off);
        off_paint += off > 10.0;
    }
    UNSCOPED_INFO(
        off_paint << " of " << count << " seams are off the painted strip, worst " << worst << " deg"
    );
    return off_paint;
}

} // namespace

TEST_CASE("Painted seam holds with XY size compensation", "[Seams][SeamPerimeters][Integration]")
{
    constexpr double height{10.0};
    constexpr double step{2.0 * std::numbers::pi / 64};
    const double elephant_foot_compensation{GENERATE(0.0, 0.2)};
    const double xy_size_compensation{GENERATE(0.0, 0.15, -0.1)};
    INFO("elefant_foot_compensation " << elephant_foot_compensation);
    INFO("xy_size_compensation " << xy_size_compensation);
    int count{0};

    SECTION("cylinder")
    {
        const std::vector<LoopStart> starts{slice_painted(
            Biz::Algorithms::TriangleMesh::its_make_cylinder(10.0, height, step),
            0.0,
            20.0f,
            elephant_foot_compensation,
            xy_size_compensation
        )};
        CHECK(count_off_paint(starts, 0.0, 20.0, count) == 0);
        CHECK(count == 50);
    }
    SECTION("bore")
    {
        // A tube: the bore is an inverted r4 cylinder inside an r10 one. Only the bore wall is
        // painted, at +Y; its loops are the starts within 7 mm of the centre.
        indexed_triangle_set tube{
            Biz::Algorithms::TriangleMesh::its_make_cylinder(10.0, height, step)
        };
        indexed_triangle_set bore{
            Biz::Algorithms::TriangleMesh::its_make_cylinder(4.0, height, step)
        };
        Domain::its_flip_triangles(bore);
        Domain::its_merge(tube, std::move(bore));
        const std::vector<LoopStart> starts{
            slice_painted(tube, 90.0, 7.0f, elephant_foot_compensation, xy_size_compensation)
        };
        CHECK(count_off_paint(starts, 90.0, 7.0, count) == 0);
        CHECK(count == 50);
    }
}

namespace {

// The lines of a counter-clockwise rectangle, as the slices of a layer below.
std::optional<Biz::Algorithms::AABBTreeLines::LinesDistancer<Linef>>
layer_below(const Vec2d& min, const Vec2d& max)
{
    const std::vector<Vec2d> corners{min, {max.x(), min.y()}, max, {min.x(), max.y()}};
    Linesf lines;
    for (std::size_t i{0}; i < corners.size(); ++i) {
        lines.emplace_back(corners[i], corners[(i + 1) % corners.size()]);
    }
    return Biz::Algorithms::AABBTreeLines::LinesDistancer<Linef>{std::move(lines)};
}

Perimeters::PerimeterPoint perimeter_point(
    const double x,
    const double y,
    const Perimeters::PointClassification classification,
    const bool is_overhang_path_end = false
)
{
    Perimeters::PerimeterPoint result;
    result.position             = Vec2d{x, y};
    result.classification       = classification;
    result.is_overhang_path_end = is_overhang_path_end;
    return result;
}

} // namespace

TEST_CASE("Common points next to an overhang rank as overhangs", "[Seams][SeamPerimeters]")
{
    // A 10 mm square; the edge from (4, 0) to (6, 0) overhangs. The layer below ends at
    // x = 3.55, so the perimeter leaves it there.
    using Perimeters::PointClassification;
    using Perimeters::PointType;
    constexpr PointClassification common{PointClassification::common};
    constexpr PointClassification embedded{PointClassification::embedded};
    constexpr PointClassification overhang{PointClassification::overhang};
    const bool path_end{GENERATE(false, true)};
    INFO("the overhang points end an overhanging extrusion path: " << path_end);
    Perimeters::PerimeterPoints points{
        perimeter_point(0.0, 0.0, common),
        perimeter_point(2.8, 0.0, common),
        perimeter_point(4.0, 0.0, overhang, path_end),
        perimeter_point(6.0, 0.0, overhang, path_end),
        perimeter_point(6.5, 0.0, embedded),
        perimeter_point(10.0, 0.0, common),
        perimeter_point(10.0, 10.0, common),
        perimeter_point(0.0, 10.0, common),
    };
    const auto below{layer_below({-5.0, -5.0}, {3.55, 15.0})};

    SECTION("within the distance")
    {
        // (2.8, 0) is 1.2 mm from the overhanging point, but only 0.75 mm from where the
        // perimeter leaves the layer below: penalised only from the end of an overhanging path.
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.9, 0.45, below);
        CHECK(points[0].classification == common);
        CHECK(points[1].classification == (path_end ? overhang : common));
        CHECK(points[4].classification == overhang);
        CHECK(points[5].classification == common);
        CHECK(points[6].classification == common);
    }
    SECTION("measured from where the perimeter leaves the layer below")
    {
        // The layer below ends at x = 3.9, 1.1 mm from (2.8, 0).
        Perimeters::Impl::classify_overhang_neighbourhood(
            points,
            0.9,
            0.45,
            layer_below({-5.0, -5.0}, {3.9, 15.0})
        );
        CHECK(points[1].classification == common);
        CHECK(points[4].classification == overhang);
    }
    SECTION("extended by max_extension at most")
    {
        // The layer below ends at x = 2: the overhang is extended to x = 3.55 only. (2.6, 0) is
        // 0.95 mm from there and stays common; a longer extension would reach it. (2.8, 0) is
        // 0.75 mm from there; a shorter extension would not reach it.
        points.insert(points.begin() + 1, perimeter_point(2.6, 0.0, common));
        Perimeters::Impl::classify_overhang_neighbourhood(
            points,
            0.9,
            0.45,
            layer_below({-5.0, -5.0}, {2.0, 15.0})
        );
        CHECK(points[0].classification == common);
        CHECK(points[1].classification == common);
        CHECK(points[2].classification == (path_end ? overhang : common));
    }
    SECTION("without a layer below")
    {
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.9, 0.45, std::nullopt);
        CHECK(points[1].classification == common);
        CHECK(points[4].classification == overhang);
    }
    SECTION("an overhang point on its own")
    {
        points[3].classification = common;
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.9, 0.45, below);
        CHECK(points[1].classification == (path_end ? overhang : common));
        CHECK(points[3].classification == common);
        CHECK(points[4].classification == embedded);
    }
    SECTION("an overhang across the start of the loop")
    {
        std::rotate(points.begin(), points.begin() + 3, points.end());
        // Now (6, 0), (6.5, 0), (10, 0), (10, 10), (0, 10), (0, 0), (2.8, 0), (4, 0).
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.9, 0.45, below);
        CHECK(points[1].classification == overhang);
        CHECK(points[2].classification == common);
        CHECK(points[5].classification == common);
        CHECK(points[6].classification == (path_end ? overhang : common));
    }
    SECTION("disabled")
    {
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.0, 0.45, below);
        CHECK(points[1].classification == common);
        CHECK(points[4].classification == embedded);
    }
    SECTION("painted points keep their classification")
    {
        points[1].type = PointType::enforcer;
        points[4].type = PointType::blocker;
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.9, 0.45, below);
        CHECK(points[1].classification == common);
        CHECK(points[4].classification == embedded);
    }
    SECTION("no common point left")
    {
        // Every common point is near the overhang: there is nowhere to move the seam to.
        Perimeters::Impl::classify_overhang_neighbourhood(points, 20.0, 0.45, below);
        CHECK(points[0].classification == common);
        CHECK(points[1].classification == common);
        CHECK(points[4].classification == embedded);
    }
    SECTION("the whole loop overhangs")
    {
        for (Perimeters::PerimeterPoint& point : points) {
            point.classification = overhang;
        }
        Perimeters::Impl::classify_overhang_neighbourhood(points, 0.9, 0.45, below);
        for (const Perimeters::PerimeterPoint& point : points) {
            CHECK(point.classification == overhang);
        }
    }
}

TEST_CASE("Overhang neighbourhood of a loop of three points", "[Seams][SeamPerimeters]")
{
    using Perimeters::PointClassification;
    Perimeters::PerimeterPoints points{
        perimeter_point(0.0, 0.0, PointClassification::overhang, true),
        perimeter_point(10.0, 0.0, PointClassification::common),
        perimeter_point(5.0, 5.0, PointClassification::common),
    };
    // The layer below ends at x = -1, out of the reach of the extension.
    Perimeters::Impl::
        classify_overhang_neighbourhood(points, 8.0, 0.45, layer_below({-5.0, -5.0}, {-1.0, 15.0}));
    CHECK(points[0].classification == PointClassification::overhang);
    CHECK(points[1].classification == PointClassification::common);
    CHECK(points[2].classification == PointClassification::overhang);
}

TEST_CASE("Nearest corner skips a corner next to an overhang", "[Seams][SeamPerimeters]")
{
    using Perimeters::AngleType;
    using Perimeters::PointClassification;
    using Perimeters::PointType;
    // A square with a convex corner at (0, 0) that ranks as an overhang, and smooth common points
    // on its sides.
    const auto perimeter{
        [](const PointClassification side_classification)
        {
            std::vector<Vec2d> positions{{0.0, 0.0}, {5.0, 0.0}, {5.0, 5.0}, {0.0, 5.0}};
            return Perimeters::Perimeter{
                0.2,
                1,
                false,
                std::move(positions),
                std::vector<double>(4, 0.0),
                std::vector<PointType>(4, PointType::common),
                {PointClassification::overhang,
                 side_classification,
                 side_classification,
                 side_classification},
                {AngleType::convex, AngleType::smooth, AngleType::smooth, AngleType::smooth}
            };
        }
    };
    const Seams::NearestCorner nearest_corner{Vec2d{0.0, 0.0}};

    SECTION("a supported common point exists")
    {
        const Perimeters::Perimeter square{perimeter(PointClassification::common)};
        CHECK(!nearest_corner(square, PointType::common, PointClassification::overhang));
        // The nearest point takes over.
        CHECK(!Seams::maybe_choose_seam_point(square, nearest_corner));
    }
    SECTION("every common point overhangs")
    {
        const Perimeters::Perimeter square{perimeter(PointClassification::overhang)};
        const std::optional<SeamChoice> choice{
            Seams::maybe_choose_seam_point(square, nearest_corner)
        };
        REQUIRE(choice);
        CHECK(choice->previous_index == 0);
        CHECK(choice->next_index == 0);
    }
}

namespace {

struct PerimeterStart
{
    Vec2d position{Vec2d::Zero()};
    double z{};
};

// Start points of the external perimeter loops and of the loops that start overhanging, and the
// heights of the layers that bridge (print bridge infill or overhanging perimeters).
std::pair<std::vector<PerimeterStart>, std::vector<double>>
external_loop_starts(const std::string& gcode, Vec2d& bounding_box_centre)
{
    using Biz::GCodeReader::GCodeReader;
    std::vector<PerimeterStart> starts;
    std::vector<double> bridge_layers;
    Vec2d bb_min{Vec2d::Constant(std::numeric_limits<double>::max())};
    Vec2d bb_max{Vec2d::Constant(std::numeric_limits<double>::lowest())};
    std::string role;
    bool in_loop{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment{line.comment()}; comment.starts_with("TYPE:")) {
                role = std::string{comment.substr(5)};
                return;
            }
            const bool extruding{line.extruding(self) && line.dist_XY(self) > 0};
            const bool bridging{role == "Overhang perimeter" || role == "Bridge infill"};
            if (extruding
                && bridging
                && (bridge_layers.empty() || bridge_layers.back() != self.z())) {
                bridge_layers.push_back(self.z());
            }
            if (extruding
                && (role == "External perimeter"
                    || role == "Perimeter"
                    || role == "Overhang perimeter"))
            {
                if (role == "External perimeter") {
                    const Vec2d to{line.new_X(self), line.new_Y(self)};
                    bb_min = bb_min.cwiseMin(to);
                    bb_max = bb_max.cwiseMax(to);
                }
                // A loop changes its role where it starts and ends overhanging; only a loop
                // that starts after a travel starts at its seam.
                if (!in_loop && role != "Perimeter") {
                    starts.push_back({Vec2d{self.x(), self.y()}, self.z()});
                }
                in_loop = true;
            } else if (line.dist_XY(self) > 0 || extruding || line.dist_Z(self) != 0) {
                in_loop = false;
            }
        }
    );
    bounding_box_centre = (bb_min + bb_max) / 2.0;
    return {starts, bridge_layers};
}

} // namespace

TEST_CASE("Seam keeps away from the anchors of a bridge", "[Seams][SeamPerimeters][Integration]")
{
    // Two cylinders (r 6 mm, 25 mm high, 30 mm apart) joined by a 6 mm wide slab at z 15..20.
    // Its first layer bridges the 18.4 mm gap between them.
    constexpr double radius{6.0};
    constexpr double distance{30.0};
    constexpr double step{2.0 * std::numbers::pi / 64};
    indexed_triangle_set its{Biz::Algorithms::TriangleMesh::its_make_cylinder(radius, 25.0, step)};
    indexed_triangle_set second{
        Biz::Algorithms::TriangleMesh::its_make_cylinder(radius, 25.0, step)
    };
    for (stl_vertex& vertex : second.vertices) {
        vertex.x() += float(distance);
    }
    Domain::its_merge(its, std::move(second));
    indexed_triangle_set slab{Biz::Algorithms::TriangleMesh::its_make_cube(distance, 6.0, 5.0)};
    for (stl_vertex& vertex : slab.vertices) {
        vertex += Vec3f{0.0f, -3.0f, 15.0f};
    }
    Domain::its_merge(its, std::move(slab));

    // The bridge is anchored in the four concave corners where the long sides of the slab meet
    // the cylinders. In mesh coordinates they are where the lines y = -3 and y = 3 cross the
    // circles; the outline is symmetric, so the mesh origin is the centre of the bounding box
    // of the external perimeters shifted by half the distance.
    const double dx{std::sqrt(radius * radius - 9.0)};
    const std::vector<Vec2d>
        anchors{{dx, -3.0}, {dx, 3.0}, {distance - dx, -3.0}, {distance - dx, 3.0}};

    const Domain::SeamPosition seam_position{
        GENERATE(Domain::SeamPosition::spAligned, Domain::SeamPosition::spNearest)
    };
    INFO("seam_position " << int(seam_position));

    Test::TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(1);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.print.items.opt("seam_position").set(seam_position);

    Print print;
    Domain::Model model;
    Test::init_print({Domain::TriangleMesh{std::move(its)}}, print, model, config);
    Vec2d centre;
    const auto [starts, bridge_layers]{external_loop_starts(Test::gcode(print), centre)};
    const Vec2d origin{centre - Vec2d{distance / 2.0, 0.0}};
    // The seam placer keeps the seam candidates twice the external perimeter width away from the
    // overhangs, and so from the anchors of a bridge.
    const Layer& top_layer{*print.objects().front()->layers().back()};
    const double min_distance{2.0 * top_layer.regions().front()->flow(frExternalPerimeter).width()};
    INFO("seams have to be " << min_distance << " mm from the bridge anchors");

    REQUIRE(!bridge_layers.empty());
    int count{0};
    int near_anchor{0};
    double closest{std::numeric_limits<double>::max()};
    for (const PerimeterStart& start : starts) {
        if (std::find(bridge_layers.begin(), bridge_layers.end(), start.z) == bridge_layers.end()) {
            continue;
        }
        ++count;
        double anchor_distance{std::numeric_limits<double>::max()};
        for (const Vec2d& anchor : anchors) {
            anchor_distance = std::min(anchor_distance, (start.position - origin - anchor).norm());
        }
        closest = std::min(closest, anchor_distance);
        near_anchor += anchor_distance < min_distance;
    }
    INFO(
        near_anchor
        << " of "
        << count
        << " seams on "
        << bridge_layers.size()
        << " bridge layers lie too close to a bridge anchor, closest "
        << closest
    );
    REQUIRE(count > 0);
    CHECK(near_anchor == 0);
}
