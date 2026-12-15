#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <libslic3r/BridgeDetector.hpp>
#include <libslic3r/ClipperUtils.hpp>
#include <libslic3r/Fill/FillBase.hpp>
#include <libslic3r/Fill/SolidOverBridges.hpp>
#include <Slic3r/Biz/Algorithms/ExPolygon.hpp>
#include <Slic3r/Biz/Algorithms/Geometry/Geometry.hpp>
#include <libslic3r/Print.hpp>
#include <libslic3r/Geometry.hpp>
#include <Slic3r/Biz/Algorithms/ModelObject.hpp>
#include <Slic3r/Biz/Algorithms/TriangleSelector.hpp>
#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>
#include <Slic3r/Domain/ConfigBoxesFDM.hpp>

#include "test_data.hpp"

using namespace Slic3r;
using Biz::GCodeReader::GCodeReader;

SCENARIO("Bridge detector", "[Bridging]") 
{
    using namespace Slic3r::Biz;

    auto check_angle = [&](const ExPolygons &lower, const ExPolygon &bridge, double expected, double tolerance = -1, double expected_coverage = -1) 
    {
        if (expected_coverage < 0)
            expected_coverage = bridge.area();
        
        BridgeDetector bridge_detector(bridge, lower, scaled<coord_t>(0.5)); // extrusion width
        if (tolerance < 0)
            tolerance = rad2deg(bridge_detector.resolution) + EPSILON;

        bridge_detector.detect_angle();
        double   result   = bridge_detector.angle;
        Polygons coverage = bridge_detector.coverage();
        THEN("correct coverage area") {
            REQUIRE(is_approx(Algorithms::Polygon::area(coverage), expected_coverage));
        }
        // our epsilon is equal to the steps used by the bridge detection algorithm
        //##use XXX; YYY [ rad2deg($result), $expected ];
        // returned value must be non-negative, check for that too
        double delta = rad2deg(result) - expected;
        if (delta >= 180. - EPSILON)
            delta -= 180;
        return result >= 0. && std::abs(delta) < tolerance;
    };
    GIVEN("O-shaped overhang") {
        auto test = [&](const Point &size, double rotate, double expected_angle, double tolerance = -1) {
            ExPolygon lower{
                Algorithms::Polygon::scaled({ {-2,-2}, {size.x()+2,-2}, {size.x()+2,size.y()+2}, {-2,size.y()+2} }),
                Algorithms::Polygon::scaled({ {0,0}, {0,size.y()}, {size.x(),size.y()}, {size.x(),0} } )
            };
            lower.rotate(deg2rad(rotate), size / 2);
            ExPolygon bridge_expoly(lower.holes.front());
            bridge_expoly.contour.reverse();
            return check_angle({ lower }, bridge_expoly, expected_angle, tolerance);
        };
        WHEN("Bridge size 20x10") {
            bool valid = test({20,10}, 0., 90.);
            THEN("bridging angle is 90 degrees") {
                REQUIRE(valid);
            }
        }
        WHEN("Bridge size 10x20") {
            bool valid = test({10,20}, 0., 0.);
            THEN("bridging angle is 0 degrees") {
                REQUIRE(valid);
            }
        }
        WHEN("Bridge size 20x10, rotated by 45 degrees") {
            bool valid = test({20,10}, 45., 135., 20.);
            THEN("bridging angle is 135 degrees") {
                REQUIRE(valid);
            }
        }
        WHEN("Bridge size 20x10, rotated by 135 degrees") {
            bool valid = test({20,10}, 135., 45., 20.);
            THEN("bridging angle is 45 degrees") {
                REQUIRE(valid);
            }
        }
    }
    GIVEN("two-sided bridge") {
        ExPolygon bridge{ Algorithms::Polygon::scaled({ {0,0}, {20,0}, {20,10}, {0,10} }) };
        ExPolygons lower { ExPolygon{ Algorithms::Polygon::scaled({ {-2,0}, {0,0}, {0,10}, {-2,10} }) } };
        lower.emplace_back(lower.front());
        lower.back().translate(scaled(Vec2d{22, 0}));
        THEN("Bridging angle 0 degrees") {
            REQUIRE(check_angle(lower, bridge, 0));
        }
    }
    GIVEN("for C-shaped overhang") {
        ExPolygon bridge{ Algorithms::Polygon::scaled({ {0,0}, {20,0}, {10,10}, {0,10} }) };
        ExPolygon lower{ Algorithms::Polygon::scaled({ {0,0}, {0,10}, {10,10}, {10,12}, {-2,12}, {-2,-2}, {22,-2}, {22,0} }) };
        bool valid = check_angle({ lower }, bridge, 135);
        THEN("Bridging angle is 135 degrees") {
            REQUIRE(valid);
        }
    }
    GIVEN("square overhang with L-shaped anchors") {
        ExPolygon bridge{ Algorithms::Polygon::scaled({ {10,10}, {20,10}, {20,20}, {10,20} }) };
        ExPolygon lower{ Algorithms::Polygon::scaled({ {10,10}, {10,20}, {20,20}, {30,30}, {0,30}, {0,0} }) };
        bool valid = check_angle({ lower }, bridge, 45., -1., bridge.area() / 2.);
        THEN("Bridging angle is 45 degrees") {
            REQUIRE(valid);
        }
    }
}

SCENARIO("Bridging integration", "[Bridging]") {

    Test::TestConfig config;
    config.print.items.opt("top_solid_layers").set(0);
            // to prevent bridging on sparse infill
    config.print.items.opt("bridge_speed").set(99.0);

    std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::bridge }, config);

    GCodeReader                 parser;
    const double                bridge_speed = config.print.items.opt("bridge_speed").get<double>() * 60.;
    // angle => length
    std::map<coord_t, double>   extrusions;
    parser.parse_buffer(gcode, [&](GCodeReader &self, const GCodeReader::GCodeLine &line)
    {
        // if the command is a T command, set the the current tool
        if (line.cmd() == "G1" && is_approx<double>(bridge_speed, line.new_F(self))) {
            // Accumulate lengths of bridging extrusions according to bridging angle.
            Line l{ self.xy_scaled(), line.new_XY_scaled(self) };
            size_t angle = scaled<coord_t>(l.direction());
            auto it = extrusions.find(angle);
            if (it == extrusions.end())
                it = extrusions.insert(std::make_pair(angle, 0.)).first;
            it->second += l.length();
        }
    });
    THEN("bridge is generated") {
        REQUIRE(! extrusions.empty());
    }
    THEN("bridge has the expected direction 0 degrees") {
        // Bridging with the longest extrusion.
        auto it_longest_extrusion = std::max_element(extrusions.begin(), extrusions.end(), 
            [](const auto &e1, const auto &e2){ return e1.second < e2.second; });
        REQUIRE(it_longest_extrusion->first == 0);
    }
}

namespace {

// A mesh made of axis aligned boxes given by their minimum corner and size. Touching boxes are
// united by slicing.
Domain::TriangleMesh boxes_mesh(const std::vector<std::pair<Vec3d, Vec3d>>& boxes)
{
    indexed_triangle_set its;
    for (const auto& [origin, size] : boxes) {
        indexed_triangle_set box =
            Biz::Algorithms::TriangleMesh::its_make_cube(size.x(), size.y(), size.z());
        for (stl_vertex& vertex : box.vertices)
            vertex += origin.cast<float>();
        Domain::its_merge(its, std::move(box));
    }
    return Domain::TriangleMesh{std::move(its)};
}

// Length of extrusions per direction in whole degrees modulo 180.
using DirectionHistogram = std::map<int, double>;

// Directions of the extrusions of the given role per layer (print_z).
std::map<double, DirectionHistogram>
extrusion_directions(const std::string& gcode, const std::string& role)
{
    std::map<double, DirectionHistogram> out;
    std::string current_role;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                current_role = std::string(comment.substr(5));
            else if (line.cmd_is("G1")
                     && current_role == role
                     && line.extruding(self)
                     && line.dist_XY(self) > 0)
            {
                const double angle =
                    std::atan2(line.new_Y(self) - self.y(), line.new_X(self) - self.x());
                const int degrees = (int(std::lround(rad2deg(angle))) % 180 + 180) % 180;
                out[self.z()][degrees] += line.dist_XY(self);
            }
        }
    );
    return out;
}

// The direction (whole degrees modulo 180) with the longest extrusions.
int dominant_direction(const DirectionHistogram& histogram)
{
    return std::max_element(
               histogram.begin(),
               histogram.end(),
               [](const auto& l, const auto& r) { return l.second < r.second; }
    )->first;
}

// Mean of the directions (whole degrees modulo 180) weighted by length.
int mean_direction(const DirectionHistogram& histogram)
{
    // The directions are periodic with 180 degrees, average them with doubled angles.
    Vec2d sum = Vec2d::Zero();
    for (const auto& [degrees, length] : histogram)
        sum +=
            length
            * Vec2d(
                std::cos(2. * deg2rad(double(degrees))),
                std::sin(2. * deg2rad(double(degrees)))
            );
    return (int(std::lround(rad2deg(0.5 * std::atan2(sum.y(), sum.x())))) + 180) % 180;
}

// Difference of two directions modulo 180 degrees, in <0, 90>.
int direction_difference(int a, int b)
{
    const int d = std::abs(a - b) % 180;
    return std::min(d, 180 - d);
}

// Directions of the extrusions of the given role on one layer (print_z), per quadrant around
// the given center: 0 is +x+y, 1 is -x+y, 2 is -x-y, 3 is +x-y.
std::map<int, DirectionHistogram> extrusion_directions_per_quadrant(
    const std::string& gcode,
    const std::string& role,
    double z,
    const Vec2d& center
)
{
    std::map<int, DirectionHistogram> out;
    std::string current_role;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                current_role = std::string(comment.substr(5));
            else if (line.cmd_is("G1")
                     && current_role == role
                     && std::abs(self.z() - z) < EPSILON
                     && line.extruding(self)
                     && line.dist_XY(self) > 0)
            {
                const Vec2d middle =
                    0.5 * Vec2d(self.x() + line.new_X(self), self.y() + line.new_Y(self)) - center;
                const int quadrant =
                    middle.x() >= 0 ? (middle.y() >= 0 ? 0 : 3) : (middle.y() >= 0 ? 1 : 2);
                const double angle =
                    std::atan2(line.new_Y(self) - self.y(), line.new_X(self) - self.x());
                const int degrees = (int(std::lround(rad2deg(angle))) % 180 + 180) % 180;
                out[quadrant][degrees] += line.dist_XY(self);
            }
        }
    );
    return out;
}

// Slices the mesh with the given overrides applied to the layers in the given range of heights.
std::string slice_with_layer_range(
    Domain::TriangleMesh&& mesh,
    const Test::TestConfig& config,
    const std::pair<double, double>& range,
    const std::function<void(Domain::VolumeSettings&)>& set_overrides
)
{
    Print print;
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "object.stl";
    Biz::Algorithms::ModelObject::add_volume(object, mesh);
    object->add_instance();
    Domain::VolumeSettings range_settings;
    set_overrides(range_settings);
    object->layer_config_ranges.insert({range, std::move(range_settings)});
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    return Test::gcode(print);
}

// Slices the mesh with a modifier mesh whose volume gets the given overrides.
std::string slice_with_modifier(
    Domain::TriangleMesh&& mesh,
    Domain::TriangleMesh&& modifier,
    const Test::TestConfig& config,
    const std::function<void(Domain::VolumeSettings&)>& set_overrides
)
{
    Print print;
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "object.stl";
    Biz::Algorithms::ModelObject::add_volume(object, mesh);
    Domain::ModelVolume* volume = Biz::Algorithms::ModelObject::
        add_volume(object, std::move(modifier), Domain::ModelVolumeType::PARAMETER_MODIFIER);
    set_overrides(volume->volume_settings);
    object->add_instance();
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    return Test::gcode(print);
}

} // namespace

SCENARIO("Bridge over a cavity enclosed by the perimeters spans the short side", "[Bridging]")
{
    // A closed box with an elongated 40 x 10 mm cavity. Its walls are thinner than the two
    // perimeters, so the perimeters of the ceiling reach over the cavity and the bridge of the
    // ceiling borders them, with no shell to expand into. The perimeters rest on the walls.
    // Bridging along the cavity would make 40 mm long bridges instead of 10 mm long ones.
    Test::TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("bridge_angle").set(0.);

    GIVEN("cavity along the X axis")
    {
        const double wall = 0.6, length = 40., width = 10.;
        const Vec3d size{length + 2 * wall, width + 2 * wall, 10.};
        const Domain::TriangleMesh mesh = boxes_mesh({
            {{0., 0., 0.}, {size.x(), size.y(), 2.}},
            {{0., 0., 8.}, {size.x(), size.y(), 2.}},
            {{0., 0., 2.}, {size.x(), wall, 6.}},
            {{0., size.y() - wall, 2.}, {size.x(), wall, 6.}},
            {{0., 0., 2.}, {wall, size.y(), 6.}},
            {{size.x() - wall, 0., 2.}, {wall, size.y(), 6.}},
        });
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(Test::slice({mesh}, config), "Bridge infill");
        THEN("the first layer of the ceiling bridges along the Y axis")
        {
            // The lower bridges are over the sparse infill of the floor.
            const auto it_ceiling = bridges.lower_bound(8. - EPSILON);
            REQUIRE(it_ceiling != bridges.end());
            const int direction = dominant_direction(it_ceiling->second);
            INFO("ceiling bridge " << direction << " deg at z " << it_ceiling->first);
            CHECK(direction_difference(direction, 90) <= 10);
        }
    }
}

SCENARIO(
    "With soluble support only the overhangs reached by the support are not bridged",
    "[Bridging]"
)
{
    // A 40 x 10 mm roof on three posts, over two gaps 14 mm wide. With the support at contact
    // distance 0 (soluble), the roof is printed on the soluble interface where the support reaches
    // it, as a solid layer; it is bridged where nothing is under it.
    Test::TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.print.items.opt("support_material_contact_distance").set(0.);
    const Domain::TriangleMesh mesh = boxes_mesh({
        {{0., 0., 0.}, {4., 10., 6.}},
        {{18., 0., 0.}, {4., 10., 6.}},
        {{36., 0., 0.}, {4., 10., 6.}},
        // The roof in two halves, so that the bottom of the left one can be painted.
        {{0., 0., 6.}, {20., 10., 2.}},
        {{20., 0., 6.}, {20., 10., 2.}},
    });
    // Over the whole gap between x = 4 and 18 mm, up to the first layer of the roof.
    const Domain::TriangleMesh under_left_gap = boxes_mesh({{{3., -1., 0.}, {16., 12., 6.5}}});

    // Lengths of the bridge infill over the left and the right gap on the first layer of the roof,
    // the layer printed on the support. The object is placed on the bed, its left edge is the
    // leftmost extrusion of that layer.
    const auto bridges = [](const std::string& gcode)
    {
        const double roof = 6.2;
        std::vector<std::tuple<double, double, double>> lines; // x of the ends, length
        double left_edge = std::numeric_limits<double>::max();
        std::string role;
        GCodeReader parser;
        parser.parse_buffer(
            gcode,
            [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
            {
                if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                    role = std::string(comment.substr(5));
                else if (line.cmd_is("G1")
                         && std::abs(self.z() - roof) < EPSILON
                         && line.extruding(self)
                         && line.dist_XY(self) > 0
                         && !role.starts_with("Support"))
                {
                    left_edge = std::min({left_edge, double(self.x()), double(line.new_X(self))});
                    if (role == "Bridge infill")
                        lines.emplace_back(self.x(), line.new_X(self), line.dist_XY(self));
                }
            }
        );
        // A bridge over both gaps may run along X across the middle post: a line is split at
        // x = 20 mm, in proportion to its extent along X.
        std::pair<double, double> out{0., 0.};
        for (const auto& [x_start, x_end, length] : lines) {
            const double from = std::min(x_start, x_end) - left_edge;
            const double to   = std::max(x_start, x_end) - left_edge;
            const double left = to - from < EPSILON ?
                (from < 20. ? 1. : 0.) :
                (std::clamp(20., from, to) - from) / (to - from);
            out.first += left * length;
            out.second += (1. - left) * length;
        }
        return out;
    };
    // Slices the mesh with a support enforcer or blocker of the given type.
    const auto slice =
        [&mesh](
            const Test::TestConfig& config,
            const Domain::TriangleMesh* volume,
            Domain::ModelVolumeType type
        )
    {
        Print print;
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name += "object.stl";
        Biz::Algorithms::ModelObject::add_volume(object, mesh);
        if (volume)
            Biz::Algorithms::ModelObject::add_volume(object, Domain::TriangleMesh{*volume}, type);
        object->add_instance();
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        return Test::gcode(print);
    };
    // Some 14 / 0.5 lines 10 mm long over a gap.
    const double gap_bridge = 14. * 10. / 0.5;

    WHEN("the support is only from an enforcer under the left gap")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::EnforcersOnly);
        const auto [left, right] =
            bridges(slice(config, &under_left_gap, Domain::ModelVolumeType::SUPPORT_ENFORCER));
        INFO(left << " mm of bridge infill over the left gap, " << right << " over the right one");
        THEN("only the right gap is bridged")
        {
            CHECK(left < 0.1 * gap_bridge);
            CHECK(right > 0.5 * gap_bridge);
        }
    }
    WHEN("the support is everywhere, but for a blocker under the left gap")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        const auto [left, right] =
            bridges(slice(config, &under_left_gap, Domain::ModelVolumeType::SUPPORT_BLOCKER));
        INFO(left << " mm of bridge infill over the left gap, " << right << " over the right one");
        THEN("only the left gap is bridged")
        {
            CHECK(left > 0.5 * gap_bridge);
            CHECK(right < 0.1 * gap_bridge);
        }
    }
    WHEN("the support is everywhere")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);
        const auto [left, right] =
            bridges(slice(config, nullptr, Domain::ModelVolumeType::MODEL_PART));
        INFO(left << " mm of bridge infill over the left gap, " << right << " over the right one");
        THEN("neither gap is bridged")
        {
            CHECK(left < 0.1 * gap_bridge);
            CHECK(right < 0.1 * gap_bridge);
        }
    }
    WHEN("the support is on enforcers only and enforced in the layers up to the roof")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::EnforcersOnly);
        config.print.items.opt("support_material_enforce_layers").set(40);
        const auto [left, right] =
            bridges(slice(config, nullptr, Domain::ModelVolumeType::MODEL_PART));
        INFO(left << " mm of bridge infill over the left gap, " << right << " over the right one");
        THEN("neither gap is bridged")
        {
            CHECK(left < 0.1 * gap_bridge);
            CHECK(right < 0.1 * gap_bridge);
        }
    }
    WHEN("the support is on enforcers only and enforced in the first layers only")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::EnforcersOnly);
        config.print.items.opt("support_material_enforce_layers").set(2);
        const auto [left, right] =
            bridges(slice(config, nullptr, Domain::ModelVolumeType::MODEL_PART));
        INFO(left << " mm of bridge infill over the left gap, " << right << " over the right one");
        THEN("both gaps are bridged")
        {
            CHECK(left > 0.5 * gap_bridge);
            CHECK(right > 0.5 * gap_bridge);
        }
    }

    // Paints the bottom of the left half of the roof as a support enforcer.
    const auto paint_enforcer_under_left_gap = [](Domain::ModelVolume& volume)
    {
        const indexed_triangle_set& its = volume.mesh().its;
        Biz::Algorithms::TriangleSelector selector{volume.mesh()};
        const auto enforcer = Domain::TriangleSelector::TriangleStateType::ENFORCER;
        for (size_t facet = 0; facet < its.indices.size(); ++facet) {
            const Vec3f& a         = its.vertices[its.indices[facet][0]];
            const Vec3f& b         = its.vertices[its.indices[facet][1]];
            const Vec3f& c         = its.vertices[its.indices[facet][2]];
            const bool facing_down = (b - a).cross(c - a).z() < 0.f;
            if (facing_down
                && std::max({a.x(), b.x(), c.x()}) < 20.5f
                && std::abs(a.z() - 6.f) < EPSILON
                && std::abs(b.z() - 6.f) < EPSILON
                && std::abs(c.z() - 6.f) < EPSILON)
                selector.set_facet(int(facet), enforcer);
        }
        // Through set_data(), which touches the timestamp, so that a print already sliced sees the change.
        volume.supported_facets.set_data(selector.serialize());
    };
    WHEN("the support is only from an enforcer painted under the left gap")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::EnforcersOnly);
        Print print;
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name += "object.stl";
        paint_enforcer_under_left_gap(*Biz::Algorithms::ModelObject::add_volume(object, mesh));
        object->add_instance();
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        const auto [left, right] = bridges(Test::gcode(print));
        INFO(left << " mm of bridge infill over the left gap, " << right << " over the right one");
        THEN("only the right gap is bridged")
        {
            CHECK(left < 0.1 * gap_bridge);
            CHECK(right > 0.5 * gap_bridge);
        }
    }
    WHEN("the support changes on a print already sliced")
    {
        config.print.items.opt("support_material").set(Domain::SupportMode::EnforcersOnly);
        Print print;
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        object->name += "object.stl";
        Domain::ModelVolume* volume = Biz::Algorithms::ModelObject::add_volume(object, mesh);
        object->add_instance();
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        const auto [left_before, right_before] = bridges(Test::gcode(print));
        INFO(
            "before: "
            << left_before
            << " mm over the left gap, "
            << right_before
            << " mm over the right one"
        );
        REQUIRE(left_before > 0.5 * gap_bridge);
        REQUIRE(right_before > 0.5 * gap_bridge);
        THEN("the bridges follow an enforcer painted under the left gap")
        {
            paint_enforcer_under_left_gap(*volume);
            Test::update_print(print, model, config);
            const auto [left, right] = bridges(Test::gcode(print));
            INFO(
                left << " mm of bridge infill over the left gap, " << right << " over the right one"
            );
            CHECK(left < 0.1 * gap_bridge);
            CHECK(right > 0.5 * gap_bridge);
        }
        THEN("the bridges follow the layers the support is enforced in")
        {
            config.print.items.opt("support_material_enforce_layers").set(40);
            Test::update_print(print, model, config);
            const auto [left, right] = bridges(Test::gcode(print));
            INFO(
                left << " mm of bridge infill over the left gap, " << right << " over the right one"
            );
            CHECK(left < 0.1 * gap_bridge);
            CHECK(right < 0.1 * gap_bridge);
        }
    }
}

SCENARIO("Bridge between posts is not anchored by supports beside it", "[Bridging]")
{
    // A 28 x 8 mm roof on two posts at its ends, with a 20 mm gap between them. Rails at least as
    // high as the posts run along both long sides of the roof, a narrow slot away from it, possibly
    // joined to the roof and to a post at one end: they do not carry the roof along the gap, the
    // bridge is to run from post to post.
    struct Case
    {
        double clearance;
        double rail_height;
        bool joined;
        int perimeters;
        double nozzle;
        double solid_infill_width;
    };

    const auto check = [](const Case& c)
    {
        Test::TestConfig config{1, c.nozzle};
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("bridge_angle").set(0.);
        config.print.items.opt("thick_bridges").set(false);
        config.print.items.opt("perimeters").set(c.perimeters);
        config.print.items.opt("solid_infill_extrusion_width")
            .set(Domain::FloatOrPercentage{c.solid_infill_width});

        const double rail = 3., length = 28., width = 8.;
        const double roof_y = rail + c.clearance, total_y = 2. * (rail + c.clearance) + width;
        std::vector<std::pair<Vec3d, Vec3d>> boxes{
            {{0., 0., 0.}, {length, total_y, 2.}},
            {{0., roof_y, 2.}, {4., width, 4.}},
            {{length - 4., roof_y, 2.}, {4., width, 4.}},
            {{0., 0., 2.}, {length, rail, c.rail_height}},
            {{0., total_y - rail, 2.}, {length, rail, c.rail_height}},
            {{0., roof_y, 6.}, {length, width, 4.}},
        };
        if (c.joined) {
            // Webs filling the slots at the left end, joining the rails to the post and the roof.
            boxes.push_back({{0., rail, 2.}, {4., c.clearance, c.rail_height}});
            boxes.push_back({{0., roof_y + width, 2.}, {4., c.clearance, c.rail_height}});
        }
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(Test::slice({boxes_mesh(boxes)}, config), "Bridge infill");
        const auto it_roof = bridges.lower_bound(6. - EPSILON);
        REQUIRE(it_roof != bridges.end());
        const int direction = dominant_direction(it_roof->second);
        INFO(
            "slot "
            << c.clearance
            << " mm, rails "
            << c.rail_height
            << " mm"
            << (c.joined ? " joined" : "")
            << ", "
            << c.perimeters
            << " perimeters, nozzle "
            << c.nozzle
            << ", solid infill "
            << c.solid_infill_width
            << " mm: roof bridge "
            << direction
            << " deg at z "
            << it_roof->first
        );
        CHECK(direction_difference(direction, 0) <= 10);
    };
    WHEN("the rails end below the roof")
    {
        check({0.25, 4., false, 0, 0.4, 0.45});
        check({0.25, 4., false, 2, 0.4, 0.45});
    }
    WHEN("the rails continue up along the roof")
    {
        check({0.25, 8., false, 0, 0.4, 0.45});
        check({0.25, 8., false, 1, 0.4, 0.8});
        check({0.25, 8., false, 2, 0.4, 0.45});
    }
    WHEN("the rails continue up along the roof, joined to it at one end")
    {
        check({0.25, 8., true, 0, 0.4, 0.45});
        check({0.25, 8., true, 1, 0.4, 0.8});
        check({0.25, 8., true, 2, 0.4, 0.45});
    }
    WHEN("the slots are 0.2 mm wide and the bridge flow 0.9 mm wide")
    {
        check({0.2, 8., false, 0, 0.8, 0.9});
        check({0.2, 8., true, 0, 0.8, 0.9});
        check({0.2, 8., false, 1, 0.8, 0.9});
        check({0.2, 8., true, 1, 0.8, 0.9});
    }
}

SCENARIO("Bridge over gyroid infill crosses its waves", "[Bridging]")
{
    // The first solid layer above sparse infill is printed as a bridge, which is to cross the waves
    // of the gyroid infill below it rather than to run along them.
    Test::TestConfig config;
    // Sparse gyroid with long anchors: next to the perimeters, the infill lines run along them.
    config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipGyroid);
    config.print.items.opt("fill_density").set(Domain::Percentage{5});
    config.print.items.opt("infill_anchor").set(Domain::FloatOrPercentage{2.});
    config.print.items.opt("infill_anchor_max").set(Domain::FloatOrPercentage{12.});
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("bridge_angle").set(0.);

    const auto check = [&config](double fill_angle)
    {
        config.print.items.opt("fill_angle").set(fill_angle);
        const std::string gcode =
            Test::slice({boxes_mesh({{{0., 0., 0.}, {40., 40., 8.}}})}, config);
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(gcode, "Bridge infill");
        const std::map<double, DirectionHistogram> infill =
            extrusion_directions(gcode, "Internal infill");
        REQUIRE(!bridges.empty());
        const auto& [bridge_z, bridge_directions] = *bridges.begin();
        // The sparse infill layer just below the bridge.
        auto it_below = infill.lower_bound(bridge_z);
        REQUIRE(it_below != infill.begin());
        --it_below;
        const int wave_direction   = mean_direction(it_below->second);
        const int bridge_direction = dominant_direction(bridge_directions);
        INFO("gyroid waves " << wave_direction << " deg, bridge " << bridge_direction << " deg");
        CHECK(direction_difference(wave_direction, bridge_direction) >= 75);
    };

    WHEN("the fill angle is 0 degrees")
    {
        check(0.);
    }
    WHEN("the fill angle is 45 degrees")
    {
        check(45.);
    }
}

SCENARIO(
    "Bridge over infill takes the direction from the pattern of the infill below",
    "[Bridging]"
)
{
    // The sparse infill below and the solid layers above it are in different height ranges with
    // different infill patterns. The direction of the bridge depends on the infill carrying it.
    Test::TestConfig config;
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.print.items.opt("fill_density").set(Domain::Percentage{5});
    config.print.items.opt("infill_anchor").set(Domain::FloatOrPercentage{2.});
    config.print.items.opt("infill_anchor_max").set(Domain::FloatOrPercentage{12.});
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("bridge_angle").set(0.);
    config.print.items.opt("fill_angle").set(0.);
    const auto box = [] { return boxes_mesh({{{0., 0., 0.}, {40., 40., 8.}}}); };
    // The top 5 layers of 0.2 mm are solid, the first of them, at 7.2 mm, is the bridge.
    const std::pair<double, double> sparse_range{0., 7.05};

    const auto first_bridge_direction = [](const std::string& gcode)
    {
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(gcode, "Bridge infill");
        REQUIRE(!bridges.empty());
        return dominant_direction(bridges.begin()->second);
    };

    GIVEN("grid infill below and gyroid solid layers above")
    {
        config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipGyroid);
        const std::string gcode = slice_with_layer_range(
            box(),
            config,
            sparse_range,
            [](Domain::VolumeSettings& settings)
            { settings.overrides.set("fill_pattern", Domain::InfillPattern::ipGrid); }
        );
        THEN("the bridge takes the same direction as over grid infill with grid solid layers")
        {
            config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipGrid);
            const int reference = first_bridge_direction(Test::slice({box()}, config));
            const int direction = first_bridge_direction(gcode);
            INFO("bridge " << direction << " deg, over grid only " << reference << " deg");
            CHECK(direction_difference(direction, reference) <= 2);
        }
    }
    GIVEN("gyroid infill below and grid solid layers above")
    {
        config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipGrid);
        const std::string gcode = slice_with_layer_range(
            box(),
            config,
            sparse_range,
            [](Domain::VolumeSettings& settings)
            { settings.overrides.set("fill_pattern", Domain::InfillPattern::ipGyroid); }
        );
        THEN("the bridge crosses the waves of the gyroid")
        {
            const std::map<double, DirectionHistogram> bridges =
                extrusion_directions(gcode, "Bridge infill");
            const std::map<double, DirectionHistogram> infill =
                extrusion_directions(gcode, "Internal infill");
            REQUIRE(!bridges.empty());
            const auto& [bridge_z, bridge_directions] = *bridges.begin();
            auto it_below                             = infill.lower_bound(bridge_z);
            REQUIRE(it_below != infill.begin());
            --it_below;
            const int wave_direction   = mean_direction(it_below->second);
            const int bridge_direction = dominant_direction(bridge_directions);
            INFO(
                "gyroid waves " << wave_direction << " deg, bridge " << bridge_direction << " deg"
            );
            CHECK(direction_difference(wave_direction, bridge_direction) >= 75);
        }
    }
}

SCENARIO("Equal bridges over gyroid infill take the same direction", "[Bridging]")
{
    // Four equal boxes of one object, with the same gyroid infill below their solid tops.
    Test::TestConfig config;
    config.print.items.opt("fill_pattern").set(Domain::InfillPattern::ipGyroid);
    config.print.items.opt("fill_density").set(Domain::Percentage{15});
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("bridge_angle").set(0.);
    const double size = 20., gap = 5.;
    std::vector<std::pair<Vec3d, Vec3d>> boxes;
    for (const double x : {0., size + gap})
        for (const double y : {0., size + gap})
            boxes.push_back({{x, y, 0.}, {size, size, 8.}});
    const std::string gcode = Test::slice({boxes_mesh(boxes)}, config);

    const std::map<double, DirectionHistogram> bridges =
        extrusion_directions(gcode, "Bridge infill");
    const std::map<double, DirectionHistogram> infill =
        extrusion_directions(gcode, "Internal infill");
    REQUIRE(!bridges.empty());
    const double bridge_z = bridges.begin()->first;
    auto it_below         = infill.lower_bound(bridge_z);
    REQUIRE(it_below != infill.begin());
    --it_below;
    const int wave_direction = mean_direction(it_below->second);
    // The object is centered on the bed, at (100, 100).
    const std::map<int, DirectionHistogram> per_box =
        extrusion_directions_per_quadrant(gcode, "Bridge infill", bridge_z, Vec2d(100., 100.));
    REQUIRE(per_box.size() == 4);
    std::vector<int> directions;
    for (const auto& [quadrant, histogram] : per_box)
        directions.push_back(dominant_direction(histogram));
    INFO(
        "gyroid waves "
        << wave_direction
        << " deg, bridges "
        << directions[0]
        << ", "
        << directions[1]
        << ", "
        << directions[2]
        << ", "
        << directions[3]
        << " deg"
    );
    for (const int direction : directions) {
        for (const int other : directions)
            CHECK(direction_difference(direction, other) <= 10);
        CHECK(direction_difference(direction, wave_direction) >= 75);
    }
}

SCENARIO("Bridge over infill ignores the pattern of a region with no infill", "[Bridging]")
{
    // Sparse infill with a modifier of 0 % infill in the middle, below the solid top. The modifier
    // has no infill lines, so its pattern is not to change the bridge, whose anchors all come from
    // the infill around it.
    Test::TestConfig config;
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(Domain::FloatOrPercentage{0.2});
    config.print.items.opt("fill_density").set(Domain::Percentage{15});
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("bridge_angle").set(0.);

    const auto bridges_with_modifier_pattern = [&config](Domain::InfillPattern pattern)
    {
        const std::string gcode = slice_with_modifier(
            boxes_mesh({{{0., 0., 0.}, {40., 40., 8.}}}),
            boxes_mesh({{{10., 10., 0.}, {20., 20., 7.05}}}),
            config,
            [pattern](Domain::VolumeSettings& settings)
            {
                settings.overrides.set("fill_pattern", pattern);
                settings.overrides.set("fill_density", Domain::Percentage{0});
            }
        );
        return extrusion_directions(gcode, "Bridge infill");
    };
    const auto check = [&](Domain::InfillPattern infill_pattern)
    {
        config.print.items.opt("fill_pattern").set(infill_pattern);
        const std::map<double, DirectionHistogram> over_infill =
            bridges_with_modifier_pattern(infill_pattern);
        const std::map<double, DirectionHistogram> over_gyroid =
            bridges_with_modifier_pattern(Domain::InfillPattern::ipGyroid);
        REQUIRE(!over_infill.empty());
        REQUIRE(!over_gyroid.empty());
        const int reference = dominant_direction(over_infill.begin()->second);
        const int direction = dominant_direction(over_gyroid.begin()->second);
        INFO(
            "bridge "
            << direction
            << " deg with a gyroid modifier, "
            << reference
            << " deg with one of the infill pattern"
        );
        CHECK(std::abs(over_gyroid.begin()->first - over_infill.begin()->first) < EPSILON);
        CHECK(direction_difference(direction, reference) <= 2);
    };
    WHEN("the infill is grid")
    {
        check(Domain::InfillPattern::ipGrid);
    }
    WHEN("the infill is rectilinear")
    {
        check(Domain::InfillPattern::ipRectilinear);
    }
}

SCENARIO("Solid infill above a bridge over infill crosses the bridge", "[Bridging]")
{
    // The first solid layer above a bridge over sparse infill is to be laid across the bridge, so
    // that its lines rest on the bridge lines rather than run along them.
    Test::TestConfig config;
    config.print.items.opt("fill_density").set(Domain::Percentage{15});
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    config.print.items.opt("skirts").set(0);

    const auto check = [&config](Domain::InfillPattern pattern, double fill_angle, double height)
    {
        config.print.items.opt("fill_pattern").set(pattern);
        config.print.items.opt("fill_angle").set(fill_angle);
        const std::string gcode =
            Test::slice({boxes_mesh({{{0., 0., 0.}, {40., 40., height}}})}, config);
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(gcode, "Bridge infill");
        const std::map<double, DirectionHistogram> solid =
            extrusion_directions(gcode, "Solid infill");
        REQUIRE(!bridges.empty());
        const auto& [bridge_z, bridge_directions] = *bridges.begin();
        const auto it_above                       = solid.upper_bound(bridge_z + EPSILON);
        REQUIRE(it_above != solid.end());
        const int bridge_direction = dominant_direction(bridge_directions);
        const int solid_direction  = dominant_direction(it_above->second);
        INFO(
            "fill angle "
            << fill_angle
            << ", height "
            << height
            << ": bridge "
            << bridge_direction
            << " deg at z "
            << bridge_z
            << ", solid infill above it "
            << solid_direction
            << " deg at z "
            << it_above->first
        );
        CHECK(direction_difference(bridge_direction, solid_direction) >= 80);
    };

    WHEN("the infill below is gyroid")
    {
        check(Domain::InfillPattern::ipGyroid, 0., 8.);
        check(Domain::InfillPattern::ipGyroid, 45., 8.);
    }
    WHEN("the infill below is rectilinear, on layers of either parity")
    {
        check(Domain::InfillPattern::ipRectilinear, 45., 8.);
        check(Domain::InfillPattern::ipRectilinear, 45., 8.2);
        check(Domain::InfillPattern::ipRectilinear, 30., 8.);
        check(Domain::InfillPattern::ipRectilinear, 30., 8.2);
    }
    WHEN("the infill below is grid")
    {
        check(Domain::InfillPattern::ipGrid, 45., 8.);
        check(Domain::InfillPattern::ipGrid, 45., 8.2);
    }
    WHEN("the solid infill is monotonic")
    {
        config.print.items.opt("top_fill_pattern").set(Domain::InfillPattern::ipMonotonicLines);
        check(Domain::InfillPattern::ipGyroid, 0., 8.);
        check(Domain::InfillPattern::ipGrid, 45., 8.);
        check(Domain::InfillPattern::ipGrid, 45., 8.2);
    }
}

// Directions of the extrusions of the given role on one layer (print_z), counting only their length
// within the given rectangle.
DirectionHistogram extrusion_directions_within(
    const std::string& gcode,
    const std::string& role,
    double z,
    const Vec2d& min,
    const Vec2d& max
)
{
    DirectionHistogram out;
    std::string current_role;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                current_role = std::string(comment.substr(5));
            else if (line.cmd_is("G1")
                     && current_role == role
                     && std::abs(self.z() - z) < EPSILON
                     && line.extruding(self)
                     && line.dist_XY(self) > 0)
            {
                const Vec2d from{self.x(), self.y()};
                const Vec2d to{line.new_X(self), line.new_Y(self)};
                std::pair<double, double> interval;
                if (!Biz::Algorithms::Geometry::liang_barsky_line_clipping_interval(
                        from,
                        Vec2d(to - from),
                        Domain::BoundingBox2d(min, max),
                        interval
                    )
                    || interval.second <= interval.first)
                    return;
                const double angle = std::atan2(to.y() - from.y(), to.x() - from.x());
                const int degrees  = (int(std::lround(rad2deg(angle))) % 180 + 180) % 180;
                out[degrees] += (interval.second - interval.first) * (to - from).norm();
            }
        }
    );
    return out;
}

SCENARIO("Solid infill above bridges of different directions crosses each of them", "[Bridging]")
{
    // One solid layer over two bridges of a roof: over a cavity along the X axis, bridged along
    // the Y axis, and over a cavity along the Y axis, bridged along the X axis. Each part of the
    // solid layer resting on a bridge is to be laid across that bridge.
    Test::TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    // Cavity A: x 4..36, y 6..14; cavity B: x 6..14, y 22..38; walls 2..8 mm high around them.
    const Domain::TriangleMesh mesh = boxes_mesh({
        {{0., 0., 0.}, {40., 40., 2.}},
        {{0., 0., 8.}, {40., 40., 3.}},
        {{0., 0., 2.}, {40., 6., 6.}},
        {{0., 14., 2.}, {40., 8., 6.}},
        {{0., 6., 2.}, {4., 8., 6.}},
        {{36., 6., 2.}, {4., 8., 6.}},
        {{0., 38., 2.}, {40., 2., 6.}},
        {{0., 22., 2.}, {6., 16., 6.}},
        {{14., 22., 2.}, {26., 16., 6.}},
    });
    const std::string gcode         = Test::slice({mesh}, config);
    const std::map<double, DirectionHistogram> bridges =
        extrusion_directions(gcode, "Bridge infill");
    const auto it_roof = bridges.lower_bound(8. - EPSILON);
    REQUIRE(it_roof != bridges.end());
    const double bridge_z                            = it_roof->first;
    const std::map<double, DirectionHistogram> solid = extrusion_directions(gcode, "Solid infill");
    const auto it_above                              = solid.upper_bound(bridge_z + EPSILON);
    REQUIRE(it_above != solid.end());
    const double solid_z = it_above->first;

    // The slicing helper centers the 40 x 40 mm object on the bed at (100, 100).
    const Vec2d offset{80., 80.};
    // The middle of each cavity, away from its edges, where the solid infill rests on the bridge.
    for (const auto& [name, min, max] :
         {std::tuple{"A", Vec2d{10., 8.}, Vec2d{30., 12.}},
          std::tuple{"B", Vec2d{8., 26.}, Vec2d{12., 34.}}})
    {
        const DirectionHistogram bridge_directions = extrusion_directions_within(
            gcode,
            "Bridge infill",
            bridge_z,
            min + offset,
            max + offset
        );
        const DirectionHistogram solid_directions =
            extrusion_directions_within(gcode, "Solid infill", solid_z, min + offset, max + offset);
        REQUIRE(!bridge_directions.empty());
        REQUIRE(!solid_directions.empty());
        const int bridge_direction = dominant_direction(bridge_directions);
        const int solid_direction  = dominant_direction(solid_directions);
        INFO(
            "cavity "
            << name
            << ": bridge "
            << bridge_direction
            << " deg at z "
            << bridge_z
            << ", solid infill above it "
            << solid_direction
            << " deg at z "
            << solid_z
        );
        CHECK(direction_difference(bridge_direction, solid_direction) >= 80);
    }
}

SCENARIO("Solid infill above a bridge keeps crossing a neighbouring bridge", "[Bridging]")
{
    // Two cavities of a roof separated by a wall: cavity A, bridged along the X axis, and cavity B
    // next to it, bridged along the Y axis, the two bridges meeting over the wall. A solid layer
    // above them runs along one of the bridges and crosses the other. The part laid across the
    // first bridge grows over its edges, but must not take the edge of the neighbouring bridge,
    // which the layer already crosses. This guards the edges of the two bridges; the solid layer
    // here has a separate surface over each cavity, so it passes without the guard too.
    Test::TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("thick_bridges").set(false);
    config.print.items.opt("top_solid_layers").set(5);
    // Cavity A: x 4..16, y 4..36; cavity B: x 19..36, y 4..14; walls 2..8 mm high around them.
    // The bridges meet at x 17.5.
    const Domain::TriangleMesh mesh = boxes_mesh({
        {{0., 0., 0.}, {40., 40., 2.}},
        {{0., 0., 8.}, {40., 40., 3.}},
        {{0., 0., 2.}, {4., 40., 6.}},
        {{36., 0., 2.}, {4., 40., 6.}},
        {{4., 0., 2.}, {32., 4., 6.}},
        {{4., 36., 2.}, {32., 4., 6.}},
        {{16., 4., 2.}, {3., 10., 6.}},
        {{16., 14., 2.}, {20., 22., 6.}},
    });
    // The slicing helper centers the 40 x 40 mm object on the bed at (100, 100).
    const Vec2d offset{80., 80.};
    // The middle of each cavity, where its bridge direction is measured, and the areas checked:
    // the middle and the edge of each cavity along the wall between them.
    const Vec2d a_min{6., 20.}, a_max{14., 34.}, b_min{22., 6.}, b_max{34., 12.};
    for (const double fill_angle : {0., 90.}) {
        config.print.items.opt("fill_angle").set(fill_angle);
        const std::string gcode = Test::slice({mesh}, config);
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(gcode, "Bridge infill");
        const auto it_roof = bridges.lower_bound(8. - EPSILON);
        REQUIRE(it_roof != bridges.end());
        const double bridge_z = it_roof->first;
        const std::map<double, DirectionHistogram> solid =
            extrusion_directions(gcode, "Solid infill");
        const auto it_above = solid.upper_bound(bridge_z + EPSILON);
        REQUIRE(it_above != solid.end());
        const double solid_z        = it_above->first;
        const auto bridge_direction = [&](const Vec2d& min, const Vec2d& max)
        {
            const DirectionHistogram directions = extrusion_directions_within(
                gcode,
                "Bridge infill",
                bridge_z,
                min + offset,
                max + offset
            );
            REQUIRE(!directions.empty());
            return dominant_direction(directions);
        };
        const int a_bridge = bridge_direction(a_min, a_max);
        const int b_bridge = bridge_direction(b_min, b_max);
        for (const auto& [name, min, max, bridge] :
             {std::tuple{"A", a_min, a_max, a_bridge},
              std::tuple{"edge of A along the wall", Vec2d{15.5, 5.}, Vec2d{17.2, 13.}, a_bridge},
              std::tuple{"B", b_min, b_max, b_bridge},
              std::tuple{"edge of B along the wall", Vec2d{17.8, 5.}, Vec2d{19.5, 13.}, b_bridge}})
        {
            const DirectionHistogram solid_directions = extrusion_directions_within(
                gcode,
                "Solid infill",
                solid_z,
                min + offset,
                max + offset
            );
            REQUIRE(!solid_directions.empty());
            const int solid_direction = dominant_direction(solid_directions);
            INFO(
                "fill angle "
                << fill_angle
                << ", "
                << name
                << ": bridge "
                << bridge
                << " deg at z "
                << bridge_z
                << ", solid infill above it "
                << solid_direction
                << " deg at z "
                << solid_z
            );
            CHECK(direction_difference(bridge, solid_direction) >= 80);
        }
    }
}

SCENARIO("Solid infill split over bridges leaves no strip too narrow to fill", "[Bridging]")
{
    // One internal solid surface of 20 x 20 mm, filled along the X axis on this layer, over a
    // bridge along the X axis and, from x = edge on, a bridge along the Y axis. The part over the
    // first bridge is laid across it; the second one the layer already crosses. The filler of
    // internal solid infill lays lines only in areas wider than four spacings, drops lines shorter
    // than 4 mm, and fills what is left along its length: along the second bridge, if the piece of
    // the surface over it is left too small.
    const double spacing = 0.45;
    const auto rectangle = [](double x0, double y0, double x1, double y1)
    {
        return Polygon{
            {scaled<coord_t>(x0), scaled<coord_t>(y0)},
            {scaled<coord_t>(x1), scaled<coord_t>(y0)},
            {scaled<coord_t>(x1), scaled<coord_t>(y1)},
            {scaled<coord_t>(x0), scaled<coord_t>(y1)},
        };
    };
    const SurfaceCollection surfaces{
        Surfaces{Surface(stInternalSolid, ExPolygon(rectangle(0., 0., 20., 20.)))}
    };
    // The bridge along the X axis spans from y = bottom.
    const auto split = [&](double edge, double bottom = -1.)
    {
        const std::vector<std::pair<float, Polygons>> bridges{
            {0.f, {rectangle(-1., bottom, edge, 21.)}},
            {float(0.5 * M_PI), {rectangle(edge, -1., 21., 21.)}},
        };
        return split_solid_over_bridges(surfaces, bridges, scaled<float>(spacing), 0., 0);
    };
    // The extrusions of the filler of internal solid infill in the parts.
    const auto fill = [&](const std::vector<Surface>& parts)
    {
        const Test::TestConfig config;
        const auto full_config{
            std::make_shared<const Domain::FullConfigFDM>(config.get_full_config())
        };
        const Domain::ObjectSettings object_settings;
        const Domain::VolumeSettings volume_settings;
        const Domain::PartialConfig object_config{{object_settings}, full_config->hw_config()};
        const Domain::PartialConfig volume_config{{volume_settings}, full_config->hw_config()};
        PrintRegionConfigView region_config{full_config, object_config, {volume_config}};
        region_config.finalize();
        ThickPolylines out;
        for (const Surface& part : parts) {
            std::unique_ptr<Fill> filler(Fill::new_from_type(Domain::InfillPattern::ipEnsuring));
            filler->region_config = region_config;
            filler->set_bounding_box(
                Domain::BoundingBox2crd{{0, 0}, {scaled<coord_t>(20.), scaled<coord_t>(20.)}}
            );
            filler->layer_id = 0;
            filler->z        = 1.;
            filler->angle    = 0.f;
            filler->spacing  = spacing;
            FillParams params;
            params.density     = 1.f;
            params.dont_adjust = false;
            params.extruder_id = 0;
            append(out, filler->fill_surface_arachne(&part, params));
        }
        return out;
    };
    // The segments of the extrusions, unscaled, with their angle to the given axis.
    const auto for_each_segment = [](const ThickPolylines& polylines, auto&& visit)
    {
        for (const ThickPolyline& polyline : polylines)
            for (size_t i = 1; i < polyline.points.size(); ++i)
                visit(
                    Vec2d{
                        unscaled<double>(polyline.points[i - 1].x()),
                        unscaled<double>(polyline.points[i - 1].y())
                    },
                    Vec2d{
                        unscaled<double>(polyline.points[i].x()),
                        unscaled<double>(polyline.points[i].y())
                    }
                );
    };
    const auto within_30_degrees = [](const Vec2d& from, const Vec2d& to, double axis)
    {
        const double angle =
            std::fmod(std::abs(std::atan2(to.y() - from.y(), to.x() - from.x()) - axis), M_PI);
        return std::min(angle, M_PI - angle) < M_PI / 6.;
    };
    // Number of the rows of lines, between y0 and y1, crossing the strip between x0 and x1: lines at least 4 mm long
    // within 30 degrees of the X axis that reach into the strip, counted once per row of a spacing.
    const auto crossings =
        [&](const ThickPolylines& polylines, double x0, double x1, double y0 = 1., double y1 = 19.)
    {
        std::set<long> rows;
        for_each_segment(
            polylines,
            [&](const Vec2d& from, const Vec2d& to)
            {
                const double y = 0.5 * (from.y() + to.y());
                if (std::min(from.x(), to.x()) < x1
                    && std::max(from.x(), to.x()) > x0
                    && y > y0
                    && y < y1
                    && (to - from).norm() >= 4.
                    && within_30_degrees(from, to, 0.))
                    rows.insert(std::lround(y / spacing));
            }
        );
        return int(rows.size());
    };
    // Length of the extrusions within the box and within 30 degrees of the given axis, of segments over 1 mm long:
    // the lines are joined at their ends by short links along the edges of their area, which are left out.
    const auto length_along =
        [&](const ThickPolylines& polylines, const Vec2d& min, const Vec2d& max, double axis)
    {
        double length = 0.;
        for_each_segment(
            polylines,
            [&](const Vec2d& from, const Vec2d& to)
            {
                std::pair<double, double> interval;
                if ((to - from).norm() > 1.
                    && within_30_degrees(from, to, axis)
                    && Biz::Algorithms::Geometry::liang_barsky_line_clipping_interval(
                        from,
                        Vec2d(to - from),
                        Domain::BoundingBox2d(min, max),
                        interval
                    )
                    && interval.second > interval.first)
                    length += (interval.second - interval.first) * (to - from).norm();
            }
        );
        return length;
    };

    for (const double edge : {19.6, 19.2, 15.8, 14.}) {
        DYNAMIC_SECTION(
            "When the bridge along the Y axis takes "
            << 20. - edge
            << " mm of the edge of the surface"
        )
        {
            const std::vector<Surface> parts = split(edge);
            const ThickPolylines polylines   = fill(parts);
            THEN("the surface is split, with no part too narrow to fill")
            {
                CHECK(parts.size() > 1);
                for (const Surface& part : parts) {
                    INFO(
                        "part of "
                        << unscaled<double>(unscaled<double>(part.expolygon.area()))
                        << " mm2"
                    );
                    CHECK(
                        !shrink_ex(ExPolygons{part.expolygon}, scaled<float>(2. * spacing)).empty()
                    );
                }
            }
            // The lines are joined at their ends by short extrusions along the edges of their area,
            // which are left out of the lengths below.
            THEN(
                "the solid infill over the bridge along the Y axis crosses it, and does not run along it"
            )
            {
                const int count      = crossings(polylines, edge, 20.);
                const double along_y = length_along(polylines, {edge, 1.}, {20., 19.}, 0.5 * M_PI);
                INFO(count << " rows of lines across it, " << along_y << " mm along it");
                CHECK(count > 0.8 * 18. / spacing);
                CHECK(along_y < 2.);
            }
            THEN("the solid infill over the middle of the bridge along the X axis crosses it")
            {
                const double along_x = length_along(polylines, {2., 1.}, {10., 19.}, 0.);
                const double along_y = length_along(polylines, {2., 1.}, {10., 19.}, 0.5 * M_PI);
                INFO(along_y << " mm across it, " << along_x << " mm along it");
                CHECK(along_y > 0.8 * 8. * 18. / spacing);
                CHECK(along_x < 2.);
            }
        }
    }
    // The rest of the surface beside the part over the bridge along the X axis is L-shaped: the full width below the
    // bridge, and a strip 4.2 mm wide over the bridge along the Y axis. The long rows below must not stand in for the
    // short ones over the strip.
    SECTION("When the bridge along the X axis starts at y = 8 mm, beside a strip 4.2 mm wide")
    {
        const std::vector<Surface> parts = split(15.8, 8.);
        const ThickPolylines polylines   = fill(parts);
        THEN("the solid infill over the strip above y = 8 mm crosses the bridge along the Y axis")
        {
            const int count      = crossings(polylines, 15.8, 20., 9., 19.);
            const double along_y = length_along(polylines, {15.8, 9.}, {20., 19.}, 0.5 * M_PI);
            INFO(count << " rows of lines across it, " << along_y << " mm along it");
            CHECK(count > 0.8 * 10. / spacing);
            CHECK(along_y < 2.);
        }
    }
}

SCENARIO("Bridge over a void crosses its short span", "[Bridging]")
{
    // A box with no infill: the first solid layer under its top is a bridge over the void, anchored
    // on the walls. Its lines are to span the short side of the box. The nearest walls of the
    // samples along a long side give the direction across the box at either end of the range of
    // directions, which used to average out to the direction along the box.
    Test::TestConfig config;
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("skirts").set(0);
    for (const auto& [name, size, expected] :
         {std::tuple{"long along the X axis", Vec3d{40., 12., 8.}, 90},
          std::tuple{"long along the Y axis", Vec3d{12., 40., 8.}, 0}})
    {
        const std::string gcode = Test::slice({boxes_mesh({{{0., 0., 0.}, size}})}, config);
        const std::map<double, DirectionHistogram> bridges =
            extrusion_directions(gcode, "Bridge infill");
        REQUIRE(!bridges.empty());
        const int direction = dominant_direction(bridges.rbegin()->second);
        INFO(name << ": bridge " << direction << " deg at z " << bridges.rbegin()->first);
        CHECK(direction_difference(direction, expected) <= 10);
    }
}

SCENARIO("Extra perimeters on overhangs leave a bridge anchored on the walls", "[Bridging]")
{
    // A closed box: its ceiling is a bridge over the cavity, anchored on all four walls. With
    // walls thinner than the two perimeters only the perimeters of the ceiling rest on them,
    // the infill does not reach them. The bridge holds all the same and is not to be replaced by
    // overhang perimeters going around the cavity. A slab sticking out from one post, far or by a
    // narrow band held on one side only, the narrowing rim of a hole and a lip of the ceiling of a
    // box sticking out beyond a wall are still covered by them.

    // Lengths of the bridge infill and of the overhang perimeters on the first layer above z, in the
    // given rectangle of the object (x0, y0, x1, y1). The object is placed on the bed: its corner is
    // taken as the lowest x and y extruded on the layer.
    const auto lengths_above =
        [](const std::string& gcode,
           double z,
           const std::array<double, 4>& region = {-1e3, -1e3, 1e3, 1e3})
    {
        struct Line
        {
            std::string role;
            double x, y, length;
        };
        std::vector<Line> lines;
        double layer = std::numeric_limits<double>::max();
        std::string role;
        GCodeReader parser;
        parser.parse_buffer(
            gcode,
            [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
            {
                if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                    role = std::string(comment.substr(5));
                else if (line.cmd_is("G1")
                         && self.z() > z + EPSILON
                         && self.z() < layer + EPSILON
                         && line.extruding(self)
                         && line.dist_XY(self) > 0)
                {
                    if (self.z() < layer - EPSILON) {
                        layer = self.z();
                        lines.clear();
                    }
                    lines.push_back(
                        {role,
                         0.5 * (self.x() + line.new_X(self)),
                         0.5 * (self.y() + line.new_Y(self)),
                         line.dist_XY(self)}
                    );
                }
            }
        );
        double x_min = std::numeric_limits<double>::max();
        double y_min = std::numeric_limits<double>::max();
        for (const Line& line : lines) {
            x_min = std::min(x_min, line.x);
            y_min = std::min(y_min, line.y);
        }
        std::pair<double, double> out{0., 0.};
        for (const Line& line : lines)
            if (const double x = line.x - x_min, y = line.y - y_min;
                x > region[0] && x < region[2] && y > region[1] && y < region[3])
            {
                if (line.role == "Bridge infill")
                    out.first += line.length;
                else if (line.role == "Overhang perimeter")
                    out.second += line.length;
            }
        return out;
    };
    for (const auto generator :
         {Domain::PerimeterGeneratorType::Classic, Domain::PerimeterGeneratorType::Arachne})
    {
        Test::TestConfig config;
        config.print.items.opt("perimeters").set(2);
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("overhangs").set(true);
        config.print.items.opt("extra_perimeters_on_overhangs").set(true);
        config.print.items.opt("perimeter_generator").set(generator);
        const char* const generator_name =
            generator == Domain::PerimeterGeneratorType::Classic ? "classic" : "arachne";

        for (const double wall : {0.6, 0.9, 3.}) {
            const double cavity     = 20.;
            const double side       = cavity + 2 * wall;
            const std::string gcode = Test::slice(
                {boxes_mesh({
                    {{0., 0., 0.}, {side, side, 2.}},
                    {{0., 0., 8.}, {side, side, 2.}},
                    {{0., 0., 2.}, {side, wall, 6.}},
                    {{0., side - wall, 2.}, {side, wall, 6.}},
                    {{0., 0., 2.}, {wall, side, 6.}},
                    {{side - wall, 0., 2.}, {wall, side, 6.}},
                })},
                config
            );
            const auto [bridge, overhang] = lengths_above(gcode, 8.);
            INFO(generator_name << ", walls " << wall << " mm");
            INFO(bridge << " mm of bridge infill, " << overhang << " mm of overhang perimeters");
            // The cavity takes some 20 / 0.5 lines 20 mm long. The perimeters along the walls may
            // overhang their inner edges, that is some 2 * 4 * 20 mm.
            CHECK(bridge > 0.5 * cavity * cavity / 0.5);
            CHECK(overhang < 0.5 * bridge);
        }

        // A 10 x 10 mm post with a 10 x 30 mm slab on it, 20 mm of it sticking out.
        const std::string gcode = Test::slice(
            {boxes_mesh({
                {{0., 0., 0.}, {10., 10., 8.}},
                {{0., 0., 8.}, {10., 30., 2.}},
            })},
            config
        );
        const auto [bridge, overhang] = lengths_above(gcode, 8.);
        INFO(generator_name << ", slab");
        INFO(bridge << " mm of bridge infill, " << overhang << " mm of overhang perimeters");
        // The part sticking out takes some 10 * 20 / 0.5 mm.
        CHECK(overhang > 0.5 * 10. * 20. / 0.5);

        // A 40 mm long slab sticking out 3 mm only, by a band held on one side, as by a wall leaning out.
        const auto [band_bridge, band_overhang] = lengths_above(
            Test::slice(
                {boxes_mesh({
                    {{0., 0., 0.}, {40., 10., 8.}},
                    {{0., 0., 8.}, {40., 13., 2.}},
                })},
                config
            ),
            8.,
            {-1e3, 10.5, 1e3, 1e3} // the band
        );
        INFO(generator_name << ", band");
        INFO(
            band_bridge << " mm of bridge infill, " << band_overhang << " mm of overhang perimeters"
        );
        CHECK(band_overhang > 0.5 * 40. * 2. / 0.5);
        CHECK(band_bridge < 0.1 * band_overhang);

        // A 20 x 20 mm hole through a block narrowing to 16 x 16 mm: a band 2 mm wide hanging into
        // the hole, held on its outer side only, as the rim of a lid. The block around anchors a
        // bridge over the band from all sides, the band is still not to be bridged.
        const auto [rim_bridge, rim_overhang] = lengths_above(
            Test::slice(
                {boxes_mesh({
                    {{0., 0., 0.}, {40., 10., 8.}},
                    {{0., 30., 0.}, {40., 10., 8.}},
                    {{0., 10., 0.}, {10., 20., 8.}},
                    {{30., 10., 0.}, {10., 20., 8.}},
                    {{0., 0., 8.}, {40., 12., 2.}},
                    {{0., 28., 8.}, {40., 12., 2.}},
                    {{0., 12., 8.}, {12., 16., 2.}},
                    {{28., 12., 8.}, {12., 16., 2.}},
                })},
                config
            ),
            8.,
            {9.5, 9.5, 30.5, 30.5} // the hole
        );
        INFO(generator_name << ", rim");
        INFO(
            rim_bridge << " mm of bridge infill, " << rim_overhang << " mm of overhang perimeters"
        );
        // The band takes some (20 * 20 - 16 * 16) / 0.5 mm.
        CHECK(rim_overhang > 0.5 * (20. * 20. - 16. * 16.) / 0.5);
        CHECK(rim_bridge < 0.1 * rim_overhang);

        // A closed box with walls thinner than the perimeters, its ceiling sticking out 3 mm beyond
        // one wall: a band held on one side only, next to the bridge over the cavity. The band
        // falls in the hull of the anchors of that bridge, it is still not to be bridged.
        for (const double wall : {0.6, 0.9}) {
            const double side                     = 20. + 2 * wall;
            const auto [lip_bridge, lip_overhang] = lengths_above(
                Test::slice(
                    {boxes_mesh({
                        {{0., 0., 0.}, {side, side, 2.}},
                        {{0., 0., 8.}, {side, side + 3., 2.}},
                        {{0., 0., 2.}, {side, wall, 6.}},
                        {{0., side - wall, 2.}, {side, wall, 6.}},
                        {{0., 0., 2.}, {wall, side, 6.}},
                        {{side - wall, 0., 2.}, {wall, side, 6.}},
                    })},
                    config
                ),
                8.,
                {-1e3, side + 0.5, 1e3, 1e3} // the lip
            );
            INFO(generator_name << ", lip beyond walls " << wall << " mm");
            INFO(lip_bridge << " mm of bridge infill");
            INFO(lip_overhang << " mm of overhang perimeters");
            CHECK(lip_overhang > 0.5 * side * 2. / 0.5);
            CHECK(lip_bridge < 0.1 * lip_overhang);
        }
    }
}

namespace {
// The extrusions of the first layer above z with bridge infill, in print order: role and the middle
// of the move relative to the lowest x and y extruded on the layer below.
struct OrderedExtrusion
{
    std::string role;
    Vec2d middle;
};

std::vector<OrderedExtrusion> extrusions_of_bridge_layer_above(const std::string& gcode, double z)
{
    std::map<double, std::vector<OrderedExtrusion>> layers;
    std::string role;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                role = std::string(comment.substr(5));
            else if (line.cmd_is("G1") && line.extruding(self) && line.dist_XY(self) > 0)
                layers[std::round(self.z() * 1000.) / 1000.].push_back(
                    {role,
                     Vec2d(
                         0.5 * (self.x() + line.new_X(self)),
                         0.5 * (self.y() + line.new_Y(self))
                     )}
                );
        }
    );
    const std::vector<OrderedExtrusion>* below = nullptr;
    for (const auto& [layer_z, extrusions] : layers) {
        if (layer_z > z + EPSILON
            && std::any_of(
                extrusions.begin(),
                extrusions.end(),
                [](const OrderedExtrusion& e) { return e.role == "Bridge infill"; }
            ))
        {
            Vec2d min{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
            if (below != nullptr)
                for (const OrderedExtrusion& e : *below)
                    min = min.cwiseMin(e.middle);
            std::vector<OrderedExtrusion> out = extrusions;
            for (OrderedExtrusion& e : out)
                e.middle -= min;
            return out;
        }
        below = &extrusions;
    }
    return {};
}

// Index of the first extrusion with one of the roles, the size if there is none.
size_t first_of(
    const std::vector<OrderedExtrusion>& extrusions,
    const std::vector<std::string>& roles,
    const std::function<bool(const Vec2d&)>& where = [](const Vec2d&) { return true; }
)
{
    for (size_t idx = 0; idx < extrusions.size(); ++idx)
        if (std::find(roles.begin(), roles.end(), extrusions[idx].role) != roles.end()
            && where(extrusions[idx].middle))
            return idx;
    return extrusions.size();
}
} // namespace

SCENARIO("Bridge next to perimeters over air is printed before them", "[Bridging][BridgeFirstE17]")
{
    // A slab sticking out 20 mm from a post: the perimeters of the slab over air would be laid first,
    // floating, with the bridge laid against them. The bridge goes first and the perimeters over air
    // are laid against it (#153). A bridge held by walls with no perimeter over air beside it, a bridge
    // far from the perimeters over air, and the infill first and no overhangs settings keep the order.
    const std::vector<std::string>
        perimeter_roles{"Perimeter", "External perimeter", "Overhang perimeter"};
    const Domain::TriangleMesh shelf = boxes_mesh({
        {{0., 0., 0.}, {10., 10., 8.}},
        {{0., 0., 8.}, {10., 30., 2.}},
    });
    for (const auto generator :
         {Domain::PerimeterGeneratorType::Classic, Domain::PerimeterGeneratorType::Arachne})
    {
        Test::TestConfig config;
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("overhangs").set(true);
        config.print.items.opt("perimeter_generator").set(generator);
        const char* const generator_name =
            generator == Domain::PerimeterGeneratorType::Classic ? "classic" : "arachne";

        {
            const std::vector<OrderedExtrusion> layer =
                extrusions_of_bridge_layer_above(Test::slice({shelf}, config), 8.);
            INFO(generator_name << ", shelf");
            const size_t bridge   = first_of(layer, {"Bridge infill"});
            const size_t overhang = first_of(layer, {"Overhang perimeter"});
            REQUIRE(bridge < layer.size());
            REQUIRE(overhang < layer.size());
            CHECK(bridge < overhang);
        }
        {
            // A closed box with walls 3 mm thick: its ceiling is a bridge held by the walls, no perimeter
            // of the ceiling lies over air.
            const std::vector<OrderedExtrusion> layer = extrusions_of_bridge_layer_above(
                Test::slice(
                    {boxes_mesh({
                        {{0., 0., 0.}, {26., 26., 2.}},
                        {{0., 0., 8.}, {26., 26., 2.}},
                        {{0., 0., 2.}, {26., 3., 6.}},
                        {{0., 23., 2.}, {26., 3., 6.}},
                        {{0., 0., 2.}, {3., 26., 6.}},
                        {{23., 0., 2.}, {3., 26., 6.}},
                    })},
                    config
                ),
                8.
            );
            INFO(generator_name << ", closed box");
            REQUIRE(first_of(layer, {"Bridge infill"}) < layer.size());
            CHECK(first_of(layer, {"Overhang perimeter"}) == layer.size());
            CHECK(first_of(layer, perimeter_roles) < first_of(layer, {"Bridge infill"}));
        }
        {
            // The closed box with its ceiling sticking out 15 mm beyond one wall: the bridge of the lip
            // goes first, the bridge over the cavity, 10 mm away behind the wall, keeps its place.
            const std::vector<OrderedExtrusion> layer = extrusions_of_bridge_layer_above(
                Test::slice(
                    {boxes_mesh({
                        {{0., 0., 0.}, {26., 26., 2.}},
                        {{0., 0., 8.}, {26., 41., 2.}},
                        {{0., 0., 2.}, {26., 3., 6.}},
                        {{0., 13., 2.}, {26., 13., 6.}},
                        {{0., 0., 2.}, {3., 26., 6.}},
                        {{23., 0., 2.}, {3., 26., 6.}},
                    })},
                    config
                ),
                8.
            );
            INFO(generator_name << ", closed box with a lip");
            const auto over_lip        = [](const Vec2d& p) { return p.y() > 27.; };
            const auto over_cavity     = [](const Vec2d& p) { return p.y() > 4. && p.y() < 12.; };
            const size_t lip_bridge    = first_of(layer, {"Bridge infill"}, over_lip);
            const size_t cavity_bridge = first_of(layer, {"Bridge infill"}, over_cavity);
            const size_t overhang      = first_of(layer, {"Overhang perimeter"});
            REQUIRE(lip_bridge < layer.size());
            REQUIRE(cavity_bridge < layer.size());
            REQUIRE(overhang < layer.size());
            CHECK(lip_bridge < overhang);
            CHECK(first_of(layer, perimeter_roles) < cavity_bridge);
        }
        {
            // A closed box with walls 5 mm thick and its ceiling sticking out 6 mm all around: the
            // perimeters over air are rings around the cavity, whose bounding boxes cover it. Only the
            // bridge of the flange beside them goes first, the bridge over the cavity, 11 mm inside the
            // rings, keeps its place.
            const std::vector<OrderedExtrusion> layer = extrusions_of_bridge_layer_above(
                Test::slice(
                    {boxes_mesh({
                        {{0., 0., 0.}, {30., 30., 2.}},
                        {{-6., -6., 8.}, {42., 42., 2.}},
                        {{0., 0., 2.}, {30., 5., 6.}},
                        {{0., 25., 2.}, {30., 5., 6.}},
                        {{0., 0., 2.}, {5., 30., 6.}},
                        {{25., 0., 2.}, {5., 30., 6.}},
                    })},
                    config
                ),
                8.
            );
            INFO(generator_name << ", closed box with a ceiling sticking out all around");
            const auto over_flange = [](const Vec2d& p)
            { return p.x() < -1. || p.x() > 31. || p.y() < -1. || p.y() > 31.; };
            const auto over_cavity = [](const Vec2d& p)
            { return p.x() > 7. && p.x() < 23. && p.y() > 7. && p.y() < 23.; };
            const size_t flange_bridge = first_of(layer, {"Bridge infill"}, over_flange);
            const size_t cavity_bridge = first_of(layer, {"Bridge infill"}, over_cavity);
            const size_t overhang      = first_of(layer, {"Overhang perimeter"});
            REQUIRE(flange_bridge < layer.size());
            REQUIRE(cavity_bridge < layer.size());
            REQUIRE(overhang < layer.size());
            CHECK(flange_bridge < overhang);
            CHECK(first_of(layer, perimeter_roles) < cavity_bridge);
        }
        {
            Test::TestConfig infill_first = config;
            infill_first.print.items.opt("infill_first").set(true);
            const std::vector<OrderedExtrusion> layer =
                extrusions_of_bridge_layer_above(Test::slice({shelf}, infill_first), 8.);
            INFO(generator_name << ", shelf, infill first");
            REQUIRE(first_of(layer, {"Bridge infill"}) < layer.size());
            CHECK(first_of(layer, {"Bridge infill"}) < first_of(layer, perimeter_roles));
        }
        {
            Test::TestConfig no_overhangs = config;
            no_overhangs.print.items.opt("overhangs").set(false);
            const std::vector<OrderedExtrusion> layer =
                extrusions_of_bridge_layer_above(Test::slice({shelf}, no_overhangs), 8.);
            INFO(generator_name << ", shelf, no overhangs");
            REQUIRE(first_of(layer, {"Bridge infill"}) < layer.size());
            CHECK(first_of(layer, {"Overhang perimeter"}) == layer.size());
            CHECK(first_of(layer, perimeter_roles) < first_of(layer, {"Bridge infill"}));
        }
    }
}

namespace {
// A run of bridge infill: extrusions printed one after the other with no travel in between.
struct BridgeRun
{
    Vec2d start;
    Vec2d end;
};

// The bridge runs of the first layer above z with bridge infill, and whether a point of that layer
// lies within the given distance of the extrusions of the layer below.
struct BridgeLayer
{
    std::vector<BridgeRun> runs;
    std::vector<std::pair<Vec2d, Vec2d>> below;

    bool held(const Vec2d& point, double distance) const
    {
        for (const auto& [a, b] : below) {
            const Vec2d ab = b - a;
            const double t = ab.squaredNorm() > 0. ?
                std::clamp((point - a).dot(ab) / ab.squaredNorm(), 0., 1.) :
                0.;
            if ((a + t * ab - point).norm() <= distance)
                return true;
        }
        return false;
    }
};

BridgeLayer bridge_layer_above(const std::string& gcode, double z)
{
    // Extrusions by layer, with the role and whether a travel went before them.
    struct Move
    {
        std::string role;
        Vec2d from, to;
        bool after_travel;
    };

    std::map<double, std::vector<Move>> layers;
    std::string role;
    bool travel = true;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:")) {
                role   = std::string(comment.substr(5));
                travel = true;
            } else if (line.cmd_is("G1") && line.dist_XY(self) > 0) {
                if (line.extruding(self)) {
                    layers[std::round(self.z() * 1000.) / 1000.].push_back(
                        {role,
                         Vec2d(self.x(), self.y()),
                         Vec2d(line.new_X(self), line.new_Y(self)),
                         travel}
                    );
                    travel = false;
                } else
                    travel = true;
            }
        }
    );
    BridgeLayer out;
    const std::vector<Move>* below = nullptr;
    for (const auto& [layer_z, moves] : layers) {
        if (layer_z > z + EPSILON
            && std::any_of(
                moves.begin(),
                moves.end(),
                [](const Move& move) { return move.role == "Bridge infill"; }
            ))
        {
            for (const Move& move : moves)
                if (move.role == "Bridge infill") {
                    if (move.after_travel || out.runs.empty())
                        out.runs.push_back({move.from, move.to});
                    else
                        out.runs.back().end = move.to;
                }
            break;
        }
        below = &moves;
    }
    if (below != nullptr)
        for (const Move& move : *below)
            out.below.emplace_back(move.from, move.to);
    return out;
}
} // namespace

SCENARIO("Bridge infill starts on its held end", "[Bridging][BridgeStartE17]")
{
    // A slab sticking out from a post: the bridge lines run from the post into the air. The first
    // bead of a run has nothing to stick to if it starts in the air, so a run that ends on the
    // post is to start on it. The width of the slab sets the number of lines and the side the
    // post is on sets which end of a line is held; together they cover a run starting at either end.
    // With the bridge angle set along the edge of the post (90 or 180 degrees, one of them is along
    // it), the lines over air float at both ends and the lines over the post are held: a run that
    // sweeps from the air to the post starts in the air.
    // A bridge between two posts is held at both ends and keeps starting on a post.
    // A monotonic bridge keeps its order and is reversed as a whole. A rectilinear bridge is chained
    // from the previous position and is left alone; its rows guard that it is not made worse.
    constexpr double held_distance = 1.;
    for (const auto& [pattern, bridge_angle] :
         {std::pair{Domain::InfillPattern::ipMonotonicLines, 0.},
          std::pair{Domain::InfillPattern::ipRectilinear, 0.},
          std::pair{Domain::InfillPattern::ipMonotonicLines, 90.},
          std::pair{Domain::InfillPattern::ipMonotonicLines, 180.},
          std::pair{Domain::InfillPattern::ipRectilinear, 180.}})
    {
        Test::TestConfig config;
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("top_fill_pattern").set(pattern);
        config.print.items.opt("bridge_angle").set(bridge_angle);
        const std::string pattern_name =
            std::string(
                pattern == Domain::InfillPattern::ipRectilinear ? "rectilinear" : "monotonic"
            )
            + ", bridge angle "
            + std::to_string(int(bridge_angle));

        for (const double width : {10., 10.5}) {
            for (const bool post_first : {true, false}) {
                const double post_y     = post_first ? 0. : 20.;
                const BridgeLayer layer = bridge_layer_above(
                    Test::slice(
                        {boxes_mesh({
                            {{0., post_y, 0.}, {width, 10., 8.}},
                            {{0., 0., 8.}, {width, 30., 2.}},
                        })},
                        config
                    ),
                    8.
                );
                INFO(
                    pattern_name
                    << ", slab "
                    << width
                    << " mm wide, post "
                    << (post_first ? "first" : "last")
                );
                REQUIRE(!layer.runs.empty());
                for (const BridgeRun& run : layer.runs) {
                    INFO("run from " << run.start.transpose() << " to " << run.end.transpose());
                    CHECK(!(
                        !layer.held(run.start, held_distance) && layer.held(run.end, held_distance)
                    ));
                }
            }
        }

        if (bridge_angle != 0.)
            continue;
        const BridgeLayer layer = bridge_layer_above(
            Test::slice(
                {boxes_mesh({
                    {{0., 0., 0.}, {10., 10., 8.}},
                    {{0., 20., 0.}, {10., 10., 8.}},
                    {{0., 0., 8.}, {10., 30., 2.}},
                })},
                config
            ),
            8.
        );
        INFO(pattern_name << ", slab between two posts");
        REQUIRE(!layer.runs.empty());
        for (const BridgeRun& run : layer.runs) {
            INFO("run from " << run.start.transpose() << " to " << run.end.transpose());
            CHECK(layer.held(run.start, held_distance));
        }
    }
}
