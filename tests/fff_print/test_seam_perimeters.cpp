#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/GCode/SeamPerimeters.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Point.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <libslic3r/GCode/SeamGeometry.hpp>
#include <libslic3r/Geometry.hpp>
#include <libslic3r/Print.hpp>
#include <Slic3r/Biz/Algorithms/ModelObject.hpp>
#include <Slic3r/Biz/Algorithms/TriangleMesh.hpp>
#include <Slic3r/Biz/Algorithms/TriangleSelector.hpp>
#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>
#include <Slic3r/Domain/ConfigBoxesFDM.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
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

// Start points of the external perimeter loops in the G-code, as angles in degrees around the
// centre of the bounding box of all external perimeters.
std::vector<double> external_perimeter_start_angles(const std::string& gcode)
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
    std::vector<double> result;
    for (const Vec2d& start : starts) {
        result.push_back(
            std::atan2(start.y() - centre.y(), start.x() - centre.x()) * 180.0 / std::numbers::pi
        );
    }
    return result;
}

} // namespace

TEST_CASE("Painted seam holds with XY size compensation", "[Seams][SeamPerimeters][Integration]")
{
    // A cylinder with a seam enforcer painted on the side facets that face +X.
    constexpr double radius{10.0};
    constexpr int facets{64};
    const Domain::TriangleMesh mesh{Biz::Algorithms::TriangleMesh::its_make_cylinder(
        radius,
        10.0,
        2.0 * std::numbers::pi / facets
    )};

    const double elephant_foot_compensation{GENERATE(0.0, 0.2)};
    const double xy_size_compensation{GENERATE(0.0, 0.15, -0.1)};
    INFO("elefant_foot_compensation " << elephant_foot_compensation);
    INFO("xy_size_compensation " << xy_size_compensation);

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
    Domain::ModelVolume& volume{*Biz::Algorithms::ModelObject::add_volume(object, mesh)};
    const indexed_triangle_set& its{volume.mesh().its};
    Biz::Algorithms::TriangleSelector selector{volume.mesh()};
    int painted{0};
    for (std::size_t facet{0}; facet < its.indices.size(); ++facet) {
        const Vec3f& a{its.vertices[its.indices[facet][0]]};
        const Vec3f& b{its.vertices[its.indices[facet][1]]};
        const Vec3f& c{its.vertices[its.indices[facet][2]]};
        const Vec3f normal{(b - a).cross(c - a).normalized()};
        if (std::abs(normal.z()) < 0.1f
            && std::abs(std::atan2(normal.y(), normal.x())) < 7.0 * std::numbers::pi / 180.0)
        {
            selector.set_facet(int(facet), Domain::TriangleSelector::TriangleStateType::ENFORCER);
            ++painted;
        }
    }
    REQUIRE(painted > 0);
    volume.seam_facets.set_data(selector.serialize());
    object->add_instance();
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);

    const std::vector<double> angles{external_perimeter_start_angles(Test::gcode(print))};
    REQUIRE(angles.size() == 50);
    int off_paint{0};
    double worst{0.0};
    for (const double angle : angles) {
        worst = std::max(worst, std::abs(angle));
        off_paint += std::abs(angle) > 10.0;
    }
    INFO(
        off_paint
        << " of "
        << angles.size()
        << " seams are off the painted strip, worst angle "
        << worst
    );
    CHECK(off_paint == 0);
}
