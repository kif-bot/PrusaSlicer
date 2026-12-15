#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/LayerRegion.hpp"
#include "libslic3r/Print.hpp"
#include "Slic3r/Biz/Algorithms/Line.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"

#include <boost/algorithm/string.hpp>

#include "test_data.hpp" // get access to init_print, etc

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

using namespace Slic3r::Test;
using namespace Slic3r;
using namespace Catch;
using Biz::GCodeReader::GCodeReader;
using Domain::BrimType;
using Domain::FloatOrPercentage;
using Domain::Percentage;
using Domain::SupportMode;

/// Helper method to find the tool used for the brim (always the first extrusion)
static int get_brim_tool(const std::string &gcode)
{
    int brim_tool	= -1;
    int tool		= -1;
	GCodeReader parser;
    parser.parse_buffer(gcode, [&tool, &brim_tool] (GCodeReader &self, const GCodeReader::GCodeLine &line)
    {
        // if the command is a T command, set the the current tool
        if (boost::starts_with(line.cmd(), "T")) {
            tool = atoi(line.cmd().data() + 1);
        } else if (line.cmd() == "G1" && line.extruding(self) && line.dist_XY(self) > 0 && brim_tool < 0) {
            brim_tool = tool;
        }
    });
    return brim_tool;
}

TEST_CASE("Skirt height is honored", "[Skirt]") {
    TestConfig config;
    config.print.items.opt("skirts").set(1);
    config.print.items.opt("skirt_height").set(5);
    config.print.items.opt("perimeters").set(0);
    config.print.items.opt("support_material_speed").set(99.0);
    // avoid altering speeds unexpectedly
    config.filament[0].items.opt("cooling").set(false);
    // avoid altering speeds unexpectedly
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});

	std::string gcode;
    SECTION("printing a single object") {
        gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
    }
    SECTION("printing multiple objects") {
        gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}, config);
    }

    std::map<double, bool> layers_with_skirt;
    double support_speed = config.print.items.opt("support_material_speed").get<double>() * MM_PER_MIN;
	GCodeReader parser;
    parser.parse_buffer(gcode, [&layers_with_skirt, &support_speed] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.extruding(self) && self.f() == Approx(support_speed)) {
            layers_with_skirt[self.z()] = 1;
        }
    });
    REQUIRE(layers_with_skirt.size() == (size_t)config.print.items.opt("skirt_height").get<int>());
}

TEST_CASE("Original Slic3r Skirt/Brim tests", "[SkirtBrim]") {
    GIVEN("A default configuration") {
	    TestConfig config{4};

        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.3});
        config.print.items.opt("gcode_comments").set(true);
        config.print.items.opt("support_material_speed").set(99.0);
        config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
        // remove noise from top/solid layers
        config.print.items.opt("top_solid_layers").set(0);
        config.print.items.opt("bottom_solid_layers").set(1);

        // avoid altering speeds unexpectedly
        for (auto& filament_settings : config.filament) {
            filament_settings.items.opt("cooling").set(false);
        }
        config.printer.items.opt("start_gcode").set("T[initial_tool]\n" );

        WHEN("Brim width is set to 5") {
            config.print.items.opt("perimeters").set(0);
            config.print.items.opt("skirts").set(0);
            config.print.items.opt("brim_type").set(BrimType::OuterOnly);
            config.print.items.opt("brim_width").set(5.0);
			THEN("Brim is generated") {
		        std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
                bool brim_generated = false;
                double support_speed = config.print.items.opt("support_material_speed").get<double>() * MM_PER_MIN;
			    GCodeReader parser;
                parser.parse_buffer(gcode, [&brim_generated, support_speed] (GCodeReader& self, const GCodeReader::GCodeLine& line) {
                    if (self.z() == Approx(0.3) || line.new_Z(self) == Approx(0.3)) {
                        if (line.extruding(self) && self.f() == Approx(support_speed)) {
                            brim_generated = true;
                        }
                    }
                });
                REQUIRE(brim_generated);
            }
        }

        WHEN("Skirt area is smaller than the brim") {
            config.print.items.opt("skirts").set(1);
            config.print.items.opt("brim_type").set(BrimType::OuterOnly);
            config.print.items.opt("brim_width").set(10.0);
            THEN("Gcode generates") {
                REQUIRE(! Slic3r::Test::slice({TestMesh::cube_20x20x20}, config).empty());
            }
        }

        WHEN("Skirt height is 0 and skirts > 0") {
            config.print.items.opt("skirts").set(2);
            config.print.items.opt("skirt_height").set(0);
            THEN("Gcode generates") {
                REQUIRE(! Slic3r::Test::slice({TestMesh::cube_20x20x20}, config).empty());
            }
        }

#if 0
        // The brim extruder without a raft is tested in test_multi.cpp, "The brim is printed by the
        // perimeter extruder of the first object".
        WHEN("Perimeter extruder = 2, support extruders = 3, raft is enabled") {
            THEN("brim is printed with same extruder as skirt") {
				config.set_deserialize_strict({
					{ "skirts",						0 },
					{ "brim_width", 				5 },
					{ "perimeter_extruder", 		2 },
					{ "support_material_extruder", 	3 },
					{ "infill_extruder", 			4 },
					{ "raft_layers", 				1 }
				});
		        std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
                int tool = get_brim_tool(gcode);
                REQUIRE(tool == config.opt_int("support_material_extruder") - 1);
            }
        }
#endif

        WHEN("brim width to 1 with layer_width of 0.5") {
            config.print.items.opt("skirts").set(0);
            config.print.items.opt("first_layer_extrusion_width").set(FloatOrPercentage{0.5});
            config.print.items.opt("brim_type").set(BrimType::OuterOnly);
            config.print.items.opt("brim_width").set(1.0);
            THEN("2 brim lines") {
		        Slic3r::Print print;
		        Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);
                REQUIRE(print.brim().entities.size() == 2);
            }
        }

#if 0
        WHEN("brim ears on a square") {
			config.set_deserialize_strict({
				{ "skirts",							0 },
				{ "first_layer_extrusion_width",	0.5 },
				{ "brim_width",						1 },
				{ "brim_ears",						1 },
				{ "brim_ears_max_angle",			91 }
			});
	        Slic3r::Print print;
	        Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);
            THEN("Four brim ears") {
                REQUIRE(print.brim().entities.size() == 4);
            }
        }

        WHEN("brim ears on a square but with a too small max angle") {
			config.set_deserialize_strict({
				{ "skirts",							0 },
				{ "first_layer_extrusion_width",	0.5 },
				{ "brim_width",						1 },
				{ "brim_ears",						1 },
				{ "brim_ears_max_angle",			89 }
				});
            THEN("no brim") {
		        Slic3r::Print print;
                Slic3r::Test::init_and_process_print({ TestMesh::cube_20x20x20 }, print, config);
                REQUIRE(print.brim().entities.size() == 0);
            }
        }
#endif

        WHEN("Object is plated with overhang support and a brim") {
            config.print.items.opt("layer_height").set(0.4);
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.4});
            config.print.items.opt("skirts").set(1);
            config.print.items.opt("skirt_distance").set(0.0);
            config.print.items.opt("perimeter_extruder").set(1 );
            config.print.items.opt("infill_extruder").set(3);

            config.print.items.opt("support_material_speed").set(99.0);
            config.print.items.opt("support_material_extruder").set(2);
            config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100.0}});

            for (auto& filament_settings : config.filament) {
                filament_settings.items.opt("cooling").set(false);
            }
            config.printer.items.opt("start_gcode").set("T[initial_tool]\n");

            THEN("overhang generates?") {
            	//FIXME does it make sense?
                REQUIRE(! Slic3r::Test::slice({TestMesh::overhang}, config).empty());
            }

            // config.set("support_material", true);      // to prevent speeds to be altered

#if 0
			// This test is not finished.
            THEN("skirt length is large enough to contain object with support") {
                CHECK(config.opt_bool("support_material")); // test is not valid if support material is off
				std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
                double support_speed = config.opt<Confi.items.optionFloat>("support_material_speed")->value * MM_PER_MIN;
				double skirt_length = 0.0;
				Points extrusion_points;
				int tool = -1;
				GCodeReader parser;
                parser.parse_buffer(gcode, [config, &extrusion_points, &tool, &skirt_length, support_speed] (GCodeReader& self, const GCodeReader::GCodeLine& line) {
                    // std::cerr << line.cmd() << "\n";
					if (boost::starts_with(line.cmd(), "T")) {
						tool = atoi(line.cmd().data() + 1);
					} else if (self.z() == Approx(config.opt<Confi.items.optionFloat>("first_layer_height")->value)) {
                        // on first layer
						if (line.extruding(self) && line.dist_XY(self) > 0) {
                            float speed = ( self.f() > 0 ?  self.f() : line.new_F(self));
                            // std::cerr << "Tool " << tool << "\n";
                            if (speed == Approx(support_speed) && tool == config.opt_int("perimeter_extruder") - 1) {
                                // Skirt uses first material extruder, support material speed.
                                skirt_length += line.dist_XY(self);
                            } else
                                extrusion_points.push_back(scaled(Vec2d{line.new_X(self}), line.new_Y(self)));
                        }
                    }
                    if (self.z() == Approx(0.3) || line.new_Z(self) == Approx(0.3)) {
                        if (line.extruding(self) && self.f() == Approx(support_speed)) {
                        }
                    }
                });
                Slic3r::Polygon convex_hull = Slic3r::Geometry::convex_hull(extrusion_points);
                double hull_perimeter = unscale<double>(convex_hull.split_at_first_point().length());
                REQUIRE(skirt_length > hull_perimeter);
            }
#endif

        }
        WHEN("Large minimum skirt length is used.") {
            config.print.items.opt("min_skirt_length").set(20.0);
            THEN("Gcode generation doesn't crash") {
                REQUIRE(! Slic3r::Test::slice({TestMesh::cube_20x20x20}, config).empty());
            }
        }
    }
}

SCENARIO("Draft shield for levitating objects", "[Skirt][DraftShield]")
{
    using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;

    GIVEN(
        "A levitating 20mm cube (10mm above the bed) with support material and draft shield enabled"
    )
    {
        Domain::TriangleMesh cube = make_cube(20.0, 20.0, 20.0);
        cube.translate(Vec3f(0.0f, 0.0f, 10.0f));

        TestConfig config;
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
        config.print.items.opt("skirts").set(1);
        config.print.items.opt("draft_shield").set(Domain::DraftShield::dsEnabled);
        config.print.items.opt("support_material").set(SupportMode::Everywhere);
        config.print.items.opt("gcode_comments").set(true);

        std::string gcode = Slic3r::Test::slice({cube}, config, false);
        REQUIRE(!gcode.empty());

        THEN("Draft shield (skirt) has no large gaps between layers")
        {
            // Parse G-code and find all Z heights with skirt.
            std::set<double> skirt_layers;
            GCodeReader parser;
            parser.parse_buffer(
                gcode,
                [&skirt_layers](GCodeReader& self, const GCodeReader::GCodeLine& line)
                {
                    if (line.raw().find("; skirt") != std::string::npos) {
                        skirt_layers.insert(self.z());
                    }
                }
            );

            REQUIRE(!skirt_layers.empty());

            // Check that there are no large gaps between consecutive skirt layers.
            // Max allowed gap is 2x layer_height. If there's a gap larger than this,
            // it means draft shield is missing on some support layers.
            const double layer_height    = config.print.items.opt("layer_height").get<double>();
            const double max_allowed_gap = layer_height * 2.;

            double prev_z = 0.;
            for (double z : skirt_layers) {
                if (prev_z > 0) {
                    double gap = z - prev_z;
                    REQUIRE(gap <= max_allowed_gap);
                }

                prev_z = z;
            }
        }
    }
}

// A tube with the outer radius r_outer and the inner radius r_inner, centered at the origin.
static void append_tube(
    std::vector<Vec3f>& vertices,
    std::vector<Domain::Index3>& faces,
    const float r_outer,
    const float r_inner,
    const float height
)
{
    constexpr int segments = 64;
    const int first        = int(vertices.size());
    // Per segment: outer bottom, outer top, inner bottom, inner top.
    for (int i = 0; i < segments; ++i) {
        const double angle = 2. * PI * i / segments;
        const float c      = float(std::cos(angle));
        const float s      = float(std::sin(angle));
        vertices.emplace_back(r_outer * c, r_outer * s, 0.f);
        vertices.emplace_back(r_outer * c, r_outer * s, height);
        vertices.emplace_back(r_inner * c, r_inner * s, 0.f);
        vertices.emplace_back(r_inner * c, r_inner * s, height);
    }
    for (int i = 0; i < segments; ++i) {
        const int ob = first + 4 * i, ot = ob + 1, ib = ob + 2, it = ob + 3;
        const int j   = first + 4 * ((i + 1) % segments);
        const int ob1 = j, ot1 = j + 1, ib1 = j + 2, it1 = j + 3;
        faces.push_back({ob, ob1, ot1}); // outer wall
        faces.push_back({ob, ot1, ot});
        faces.push_back({ib, it1, ib1}); // inner wall
        faces.push_back({ib, it, it1});
        faces.push_back({ot, ot1, it1}); // top
        faces.push_back({ot, it1, it});
        faces.push_back({ob, ib1, ob1}); // bottom
        faces.push_back({ob, ib, ib1});
    }
}

// prusa3d/PrusaSlicer#13559: an object whose first layer has several ExPolygons (a tube standing
// in the hole of another tube) lost the inner brim of its innermost hole as soon as it had more
// than one instance.
TEST_CASE("Inner brim of an object with several instances", "[SkirtBrim]")
{
    using Biz::Algorithms::TriangleMesh::construct;

    // D30/26 tube with a D14/10 tube inside its hole: two ExPolygons, the inner one has the
    // innermost hole (radius 5 mm).
    constexpr double inner_hole_radius = 5.;
    std::vector<Vec3f> vertices;
    std::vector<Domain::Index3> faces;
    append_tube(vertices, faces, 15.f, 13.f, 5.f);
    append_tube(vertices, faces, 7.f, float(inner_hole_radius), 5.f);
    const Domain::TriangleMesh tube_in_tube = construct(std::move(vertices), std::move(faces));

    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("brim_type").set(BrimType::OuterAndInner);
    config.print.items.opt("brim_width").set(3.0);
    config.print.items.opt("brim_separation").set(0.1);

    struct BrimStats
    {
        double length = 0.;
        // Brim length inside the innermost hole, per instance.
        std::vector<double> innermost_hole_length;
    };

    auto brim_stats = [&tube_in_tube, &config](const unsigned instances)
    {
        Slic3r::Print print;
        Domain::Model model;
        Slic3r::Test::init_print({tube_in_tube}, print, model, config, instances);
        // Keep the instances apart, so that their outer brims do not clip each other.
        for (size_t i = 0; i < instances; ++i)
            model.objects.front()->instances[i]->set_offset(Domain::X, 50. + 50. * double(i));
        Slic3r::Test::update_print(print, model, config);
        print.process();
        REQUIRE(print.objects().size() == 1);
        REQUIRE(print.objects().front()->instances().size() == instances);

        Domain::Polylines polylines;
        print.brim().collect_polylines(polylines);

        BrimStats stats;
        for (const PrintInstance& instance : print.objects().front()->instances()) {
            const Vec2d center = unscaled(instance.shift());
            double length      = 0.;
            for (const Domain::Polyline& polyline : polylines)
                for (size_t i = 1; i < polyline.points.size(); ++i) {
                    const Vec2d a = unscaled(polyline.points[i - 1]);
                    const Vec2d b = unscaled(polyline.points[i]);
                    if ((a - center).norm() < inner_hole_radius
                        && (b - center).norm() < inner_hole_radius)
                        length += (b - a).norm();
                }
            stats.innermost_hole_length.emplace_back(length);
        }
        for (const Domain::Polyline& polyline : polylines)
            for (size_t i = 1; i < polyline.points.size(); ++i)
                stats.length +=
                    (unscaled(polyline.points[i]) - unscaled(polyline.points[i - 1])).norm();
        return stats;
    };

    const BrimStats single = brim_stats(1);
    REQUIRE(single.innermost_hole_length.front() > 0.);

    const BrimStats twice = brim_stats(2);
    for (const double length : twice.innermost_hole_length)
        CHECK(length == Approx(single.innermost_hole_length.front()).epsilon(0.01));
    CHECK(twice.length == Approx(2. * single.length).epsilon(0.01));
}

namespace {

// A prism of the given height over a triangle with a sharp tip at the origin, length along +X and
// width at the back: the first layer tapers to a tip thinner than any extrusion.
Domain::TriangleMesh wedge_mesh(const float length, const float width, const float height)
{
    std::vector<Vec3f> vertices{
        {0.f, 0.f, 0.f},
        {length, -0.5f * width, 0.f},
        {length, 0.5f * width, 0.f},
        {0.f, 0.f, height},
        {length, -0.5f * width, height},
        {length, 0.5f * width, height},
    };
    std::vector<Domain::Index3> faces{
        {0, 2, 1},
        {3, 4, 5},
        {0, 1, 4},
        {0, 4, 3},
        {1, 2, 5},
        {1, 5, 4},
        {2, 0, 3},
        {2, 3, 5},
    };
    return Biz::Algorithms::TriangleMesh::construct(std::move(vertices), std::move(faces));
}

// Area covered by the extrusions of the first layer of the (single instance) object, in print coordinates.
Polygons first_layer_extrusions_area(const PrintObject& object)
{
    Polygons covered;
    for (const LayerRegion* region : object.layers().front()->regions()) {
        region->perimeters().polygons_covered_by_width(covered, float(SCALED_EPSILON));
        region->fills().polygons_covered_by_width(covered, float(SCALED_EPSILON));
        region->thin_fills().polygons_covered_by_width(covered, float(SCALED_EPSILON));
    }
    Polygons area     = union_(covered);
    const Point shift = object.instances().front().shift();
    for (Polygon& polygon : area)
        polygon.translate(shift.x(), shift.y());
    return area;
}

Polylines brim_polylines(const Print& print)
{
    Polylines polylines;
    print.brim().collect_polylines(polylines);
    return polylines;
}

// Distance of the point farthest from the area, over all the points of the polylines.
double max_distance_from(const Polylines& polylines, const Polygons& area)
{
    const Lines lines = Biz::Algorithms::Polygon::to_lines(area);
    double max_out    = 0.;
    for (const Polyline& polyline : polylines)
        for (const Point& point : polyline.points) {
            if (Biz::Algorithms::Polygon::contains(area, point))
                continue;
            double distance = std::numeric_limits<double>::max();
            for (const Line& line : lines)
                distance = std::min(distance, Biz::Algorithms::Line::distance_to(line, point));
            max_out = std::max(max_out, unscale<double>(distance));
        }
    return max_out;
}

} // namespace

SCENARIO("Brim follows the printed first layer, not the sliced shape", "[SkirtBrim]")
{
    // prusa3d/PrusaSlicer#15069: the brim wrapped around the whole sliced tip of a wedge, up to 4 mm
    // beyond the last extrusion of the first layer.
    const double brim_width      = 5.;
    const double brim_separation = 0.1;

    const auto brim_config = [&](const double nozzle_diameter)
    {
        TestConfig config{1, nozzle_diameter};
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("brim_type").set(BrimType::OuterOnly);
        config.print.items.opt("brim_width").set(brim_width);
        config.print.items.opt("brim_separation").set(brim_separation);
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
        return config;
    };

    GIVEN("A wedge 150 mm long and 5 mm wide tapering to a sharp tip")
    {
        const double nozzle_diameter = GENERATE(0.4, 0.6);
        Print print;
        Slic3r::Test::init_and_process_print(
            {wedge_mesh(150.f, 5.f, 1.f)},
            print,
            brim_config(nozzle_diameter)
        );
        REQUIRE(print.objects().size() == 1);

        THEN(
            "No point of the brim is farther from the first layer extrusions than brim width + separation + margin"
        )
        {
            // The brim source reaches 1.5 nozzle diameters beyond the extrusions (Brim.cpp).
            const double margin  = 1.5 * nozzle_diameter;
            const Polylines brim = brim_polylines(print);
            REQUIRE(!brim.empty());
            const double stand_off =
                max_distance_from(brim, first_layer_extrusions_area(*print.objects().front()));
            INFO(
                "nozzle "
                << nozzle_diameter
                << " mm: farthest brim point is "
                << stand_off
                << " mm from the first layer extrusions"
            );
            CHECK(stand_off <= brim_width + brim_separation + margin);
        }
    }

    GIVEN("A 20 mm cube, whose first layer is printed up to its outline")
    {
        Print print;
        Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, brim_config(0.4));

        THEN("The brim is the same as without the limit to the printed area")
        {
            const Polylines brim = brim_polylines(print);
            double length        = 0.;
            for (const Polyline& polyline : brim)
                length += unscale<double>(polyline.length());
            // The brim of this cube before the limit to the printed area is 757.579 mm long. The tolerance leaves room
            // for unrelated changes of the brim chaining.
            CHECK(length == Approx(757.579).epsilon(0.005));
        }
    }

    GIVEN(
        "A 20 mm cube without bottom layers, its first layer printed sparsely or only by its perimeters"
    )
    {
        const double fill_density = GENERATE(0., 15.);
        TestConfig config         = brim_config(0.4);
        config.print.items.opt("brim_type").set(BrimType::OuterAndInner);
        config.print.items.opt("bottom_solid_layers").set(0);
        config.print.items.opt("fill_density").set(Domain::Percentage{fill_density});
        Print print;
        Slic3r::Test::init_and_process_print({TestMesh::cube_20x20x20}, print, config);

        THEN("The unprinted interior gets no brim, the outside keeps its brim")
        {
            const Polylines brim = brim_polylines(print);
            REQUIRE(!brim.empty());
            Point min =
                Point(std::numeric_limits<coord_t>::max(), std::numeric_limits<coord_t>::max());
            Point max = Point(
                std::numeric_limits<coord_t>::lowest(),
                std::numeric_limits<coord_t>::lowest()
            );
            for (const Polygon& polygon : first_layer_extrusions_area(*print.objects().front()))
                for (const Point& point : polygon.points) {
                    min = min.cwiseMin(point);
                    max = max.cwiseMax(point);
                }
            size_t inside = 0;
            for (const Polyline& polyline : brim)
                for (const Point& point : polyline.points)
                    if (point.x() > min.x()
                        && point.x() < max.x()
                        && point.y() > min.y()
                        && point.y() < max.y())
                        ++inside;
            INFO(
                "fill density "
                << fill_density
                << " %: "
                << inside
                << " brim points inside the cube"
            );
            CHECK(inside == 0);
        }
    }
}
