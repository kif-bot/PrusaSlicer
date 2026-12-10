#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <libslic3r/BridgeDetector.hpp>
#include <libslic3r/Print.hpp>
#include <libslic3r/Geometry.hpp>
#include <Slic3r/Biz/Algorithms/ModelObject.hpp>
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
