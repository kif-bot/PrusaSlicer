#include <libslic3r/Point.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <libslic3r/GCode/SeamAligned.hpp>
#include <libslic3r/SlicesToTriangleMesh.hpp>
#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>
#include "test_data.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <numbers>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Seams;
using namespace Catch;

constexpr bool debug_files{false};

namespace AlignedTest {
Perimeters::Perimeter get_perimeter() {
    const double slice_z{1.0};
    const std::size_t layer_index{};
    std::vector<Vec2d> positions{{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}, {0.0, 0.5}};
    std::vector<double> angles(positions.size(), -M_PI / 2.0);
    angles[4] = 0.0;
    std::vector<Perimeters::PointType> point_types(positions.size(), Perimeters::PointType::common);
    std::vector<Perimeters::PointClassification>
        point_classifications{positions.size(), Perimeters::PointClassification::common};
    std::vector<Perimeters::AngleType> angle_type(positions.size(), Perimeters::AngleType::concave);
    angle_type[4] = Perimeters::AngleType::smooth;

    return {
        slice_z,
        layer_index,
        false,
        std::move(positions),
        std::move(angles),
        std::move(point_types),
        std::move(point_classifications),
        std::move(angle_type)};
}
} // namespace AlignedTest

TEST_CASE("Snap to angle", "[Seams][SeamAligned]") {
    const Vec2d point{0.0, 0.4};
    const std::size_t search_start{4};
    const Perimeters::Perimeter perimeter{AlignedTest::get_perimeter()};

    std::optional<std::size_t> snapped_to{
        Aligned::Impl::snap_to_angle(point, search_start, perimeter, 0.5)};

    REQUIRE(snapped_to);
    CHECK(*snapped_to == 0);

    snapped_to = Aligned::Impl::snap_to_angle(point, search_start, perimeter, 0.3);
    REQUIRE(!snapped_to);
}

TEST_CASE("Get seam options", "[Seams][SeamAligned]") {
    Perimeters::Perimeter perimeter{AlignedTest::get_perimeter()};
    const Vec2d prefered_position{0.0, 0.3};

    Aligned::Impl::SeamOptions options{Aligned::Impl::get_seam_options(
        perimeter, prefered_position, *perimeter.common_points.common_points, 0.4
    )};

    CHECK(options.closest == 4);
    CHECK(options.adjacent == 0);
    CHECK((options.on_edge - Vec2d{0.0, 0.3}).norm() == Approx(0.0));
    REQUIRE(options.snapped);
    CHECK(options.snapped == 0);
}

struct PickSeamOptionFixture
{
    Perimeters::Perimeter perimeter{AlignedTest::get_perimeter()};

    Aligned::Impl::SeamOptions options{
        4,               // closest
        0,               // adjacent
        true,            // forward
        false,           // snapped
        Vec2d{0.0, 0.3}, // on_edge
    };
};

TEST_CASE_METHOD(PickSeamOptionFixture, "Pick seam option", "[Seams][SeamAligned]") {
    auto [previous_index, next_index, position]{pick_seam_option(perimeter, options)};
    CHECK(previous_index == next_index);
    CHECK((position - Vec2d{0.0, 0.0}).norm() == Approx(0.0));
}

TEST_CASE_METHOD(PickSeamOptionFixture, "Pick seam option picks enforcer", "[Seams][SeamAligned]") {
    perimeter.point_types[4] = Perimeters::PointType::enforcer;

    auto [previous_index, next_index, position]{pick_seam_option(perimeter, options)};
    CHECK(previous_index == next_index);
    CHECK((position - Vec2d{0.0, 0.5}).norm() == Approx(0.0));
}

TEST_CASE_METHOD(PickSeamOptionFixture, "Nearest point", "[Seams][SeamAligned]") {
    const std::optional<SeamChoice> result{Aligned::Impl::Nearest{Vec2d{0.4, -0.1}, 0.2}(
        perimeter, Perimeters::PointType::common, Perimeters::PointClassification::common
    )};
    CHECK(result->previous_index == 0);
    CHECK(result->next_index == 1);
    CHECK((result->position - Vec2d{0.4, 0.0}).norm() == Approx(0.0));
}

TEST_CASE_METHOD(PickSeamOptionFixture, "Least visible point", "[Seams][SeamAligned]") {
    std::vector<double> precalculated_visibility{};
    for (std::size_t i{0}; i < perimeter.positions.size(); ++i) {
        precalculated_visibility.push_back(-static_cast<double>(i));
    }
    Aligned::Impl::LeastVisible least_visible{precalculated_visibility};
    const std::optional<SeamChoice> result{least_visible(
        perimeter, Perimeters::PointType::common, Perimeters::PointClassification::common
    )};
    CHECK(result->previous_index == 4);
    CHECK(result->next_index == 4);
    CHECK((result->position - Vec2d{0.0, 0.5}).norm() == Approx(0.0));
}

TEST_CASE_METHOD(Test::SeamsFixture, "Generate aligned seam", "[Seams][SeamAligned][Integration]") {
    Seams::Perimeters::LayerPerimeters perimeters{
        Seams::Perimeters::create_perimeters(projected, layer_infos, painting, params.perimeter)};
    Seams::Shells::Shells<> shells{
        Seams::Shells::create_shells(std::move(perimeters), params.max_distance)};

    const std::vector<std::vector<SeamPerimeterChoice>> seam{
        Aligned::get_object_seams(std::move(shells), visibility_calculator, params.aligned)};

    if constexpr (debug_files) {
        std::ofstream csv{"aligned_seam.csv"};
        Test::serialize_seam(csv, seam);
    }
}

TEST_CASE_METHOD(Test::SeamsFixture, "Calculate visibility", "[Seams][SeamAligned][Integration]") {
    if constexpr (debug_files) {
        std::ofstream csv{"visibility.csv"};
        csv << "x,y,z,visibility,total_visibility" << std::endl;

        Seams::Perimeters::LayerPerimeters perimeters{
            Seams::Perimeters::create_perimeters(projected, layer_infos, painting, params.perimeter)};

        Seams::Shells::Shells<> shells{
            Seams::Shells::create_shells(std::move(perimeters), params.max_distance)};
        for (const Shells::Shell<> &shell : shells) {
            for (const Shells::Slice<> &slice : shell) {
                for (std::size_t index{0}; index < slice.boundary.positions.size(); ++index) {
                    const Vec2d &position{slice.boundary.positions[index]};
                    const double point_visibility{visibility.calculate_point_visibility(
                        to_3d(position.cast<float>(), slice.boundary.slice_z)
                    )};
                    const double total_visibility{
                        visibility_calculator(SeamChoice{index, index, position}, slice.boundary)};

                    // clang-format off
                    csv <<
                        position.x() << "," <<
                        position.y() << "," <<
                        slice.boundary.slice_z << "," <<
                        point_visibility << "," <<
                        total_visibility << std::endl;
                    // clang-format on
                }
            }
        }
    }
}

namespace AlignedTest {
struct GCodeLoop
{
    Vec2d start;
    std::vector<Vec2d> points;
};

// The loops of the given extrusion role in the G-code, per layer z.
std::map<double, std::vector<GCodeLoop>>
get_loops(const std::string& gcode, const std::string& role)
{
    using Biz::GCodeReader::GCodeReader;
    std::map<double, std::vector<GCodeLoop>> result;
    std::string current_role;
    bool in_loop{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment{line.comment()}; comment.starts_with("TYPE:")) {
                current_role = std::string{comment.substr(5)};
                in_loop      = false;
                return;
            }
            const bool extruding{line.extruding(self) && line.dist_XY(self) > 0};
            if (extruding && current_role == role) {
                std::vector<GCodeLoop>& loops{result[std::round(self.z() * 100.0) / 100.0]};
                if (!in_loop) {
                    const Vec2d start{self.x(), self.y()};
                    loops.push_back({start, {start}});
                }
                loops.back().points.emplace_back(line.new_X(self), line.new_Y(self));
                in_loop = true;
            } else if (line.dist_XY(self) > 0 || extruding) {
                in_loop = false;
            }
        }
    );
    return result;
}

Vec2d get_nearest_point(const std::vector<Vec2d>& polyline, const Vec2d& point)
{
    Vec2d result{polyline.front()};
    double min_distance{std::numeric_limits<double>::max()};
    for (std::size_t i{1}; i < polyline.size(); ++i) {
        const Vec2d& a{polyline[i - 1]};
        const Vec2d ab{polyline[i] - a};
        const double t{
            ab.squaredNorm() > 0.0 ?
                std::clamp((point - a).dot(ab) / ab.squaredNorm(), 0.0, 1.0) :
                0.0
        };
        const Vec2d candidate{a + t * ab};
        if ((candidate - point).norm() < min_distance) {
            min_distance = (candidate - point).norm();
            result       = candidate;
        }
    }
    return result;
}

// On each layer with a single outer loop: the distance of each inner loop start from the point of
// that loop nearest the outer seam.
std::vector<double> get_inner_seam_offsets(const std::string& gcode)
{
    const auto outer_loops{get_loops(gcode, "External perimeter")};
    const auto inner_loops{get_loops(gcode, "Perimeter")};
    std::vector<double> result;
    for (const auto& [z, outer] : outer_loops) {
        if (outer.size() != 1 || !inner_loops.contains(z)) {
            continue;
        }
        for (const GCodeLoop& loop : inner_loops.at(z)) {
            const Vec2d nearest{get_nearest_point(loop.points, outer.front().start)};
            result.push_back((loop.start - nearest).norm());
        }
    }
    return result;
}

Test::TestConfig get_seam_config()
{
    Test::TestConfig config;
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(1);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("seam_position").set(Domain::SeamPosition::spAligned);
    return config;
}

Domain::TriangleMesh extrude(const Points& contour, const double height)
{
    return slices_to_mesh({ExPolygons{ExPolygon{Polygon{contour}}}}, 0.0, 0.2, height);
}
} // namespace AlignedTest

TEST_CASE("Seam of an inner loop far from the outer seam", "[Seams][SeamAligned][Integration]")
{
    // A U of two rails (100 x 2.5 mm) joined by a 1 mm end wall, with the inner corners rounded
    // (r 3 mm). One external perimeter goes around the whole U, while each rail gets an inner
    // perimeter loop of its own, up to 78 mm away from the outer seam.
    constexpr double rail{2.5};
    constexpr double end_wall{1.0};
    constexpr double radius{3.0};
    constexpr int arc_segments{8};
    const auto to_point{[](const double x, const double y) { return Point{scaled(x), scaled(y)}; }};
    Points u{
        to_point(0.0, 0.0),
        to_point(100.0, 0.0),
        to_point(100.0, 80.0),
        to_point(0.0, 80.0),
        to_point(0.0, 80.0 - rail)
    };
    for (const double center_y : {80.0 - rail - radius, rail + radius}) {
        const double start_angle{center_y > 40.0 ? 90.0 : 0.0};
        for (int i{0}; i <= arc_segments; ++i) {
            const double angle{(start_angle - 90.0 * i / arc_segments) * std::numbers::pi / 180.0};
            u.push_back(to_point(
                100.0 - end_wall - radius + radius * std::cos(angle),
                center_y + radius * std::sin(angle)
            ));
        }
    }
    u.push_back(to_point(0.0, rail));
    const Domain::TriangleMesh mesh{AlignedTest::extrude(u, 10.0)};

    Test::TestConfig config{AlignedTest::get_seam_config()};
    config.print.items.opt("perimeters").set(2);
    const auto generator{
        GENERATE(Domain::PerimeterGeneratorType::Arachne, Domain::PerimeterGeneratorType::Classic)
    };
    config.print.items.opt("perimeter_generator").set(generator);
    SECTION("Without staggered inner seams")
    {
        config.print.items.opt("staggered_inner_seams").set(false);
    }
    SECTION("With staggered inner seams")
    {
        config.print.items.opt("staggered_inner_seams").set(true);
    }

    const std::string gcode{Test::slice({mesh}, config)};
    const std::vector<double> offsets{AlignedTest::get_inner_seam_offsets(gcode)};

    // The seam of each inner loop should be where the loop comes nearest to the outer seam.
    const auto far{std::count_if(
        offsets.begin(),
        offsets.end(),
        [](const double offset) { return offset > 3.0; }
    )};
    INFO(
        (generator == Domain::PerimeterGeneratorType::Arachne ? "Arachne: " : "Classic: ")
        << far
        << " of "
        << offsets.size()
        << " inner loop seams are more than 3 mm off, the worst "
        << (offsets.empty() ? 0.0 : *std::max_element(offsets.begin(), offsets.end()))
    );
    REQUIRE(!offsets.empty());
    CHECK(far == 0);
}

TEST_CASE("Seam of an inner loop of the same wall", "[Seams][SeamAligned][Integration]")
{
    // A cylinder (r 10 mm) with three perimeters: its two inner loops lie within one wall of the
    // outer loop, so they keep the projection along the normal and, if enabled, the staggering.
    constexpr int segments{64};
    Points circle;
    for (int i{0}; i < segments; ++i) {
        const double angle{2.0 * std::numbers::pi * i / segments};
        circle.emplace_back(scaled(10.0 * std::cos(angle)), scaled(10.0 * std::sin(angle)));
    }
    const Domain::TriangleMesh mesh{AlignedTest::extrude(circle, 5.0)};

    Test::TestConfig config{AlignedTest::get_seam_config()};
    config.print.items.opt("perimeters").set(3);
    const auto generator{
        GENERATE(Domain::PerimeterGeneratorType::Arachne, Domain::PerimeterGeneratorType::Classic)
    };
    config.print.items.opt("perimeter_generator").set(generator);
    const bool staggered{GENERATE(false, true)};
    config.print.items.opt("staggered_inner_seams").set(staggered);

    const std::vector<double> offsets{
        AlignedTest::get_inner_seam_offsets(Test::slice({mesh}, config))
    };
    REQUIRE(!offsets.empty());
    for (const double offset : offsets) {
        INFO(
            (generator == Domain::PerimeterGeneratorType::Arachne ? "Arachne" : "Classic")
            << (staggered ? ", staggered" : "")
            << ": inner seam "
            << offset
            << " mm from the loop point nearest the outer seam"
        );
        if (staggered) {
            // Staggering moves each inner seam along the wall by about its depth.
            CHECK(offset > 0.2);
            CHECK(offset < 3.0);
        } else {
            CHECK(offset < 0.2);
        }
    }
}
