/**
 * Mostly ported from t/gcode.t
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <memory>
#include <numbers>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <fstream>
#include <map>
#include <span>
#include <vector>

#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "libslic3r/GCode.hpp"
#include "libslic3r/Geometry/ConvexHull.hpp"
#include "test_data.hpp"
#include <boost/lexical_cast.hpp>

using namespace Slic3r;
using namespace Test;
using namespace Catch;
using Domain::FloatOrPercentage;
using Domain::Percentage;

using Biz::GCodeReader::GCodeReader;

constexpr bool debug_files = false;

TEST_CASE("Origin manipulation", "[GCode]") {
    Print print;
    TestConfig test_config;
    print.set_config(test_config.get_view());
	Slic3r::GCodeGenerator gcodegen{&print};
	WHEN("set_origin to (10,0)") {
    	gcodegen.set_origin(Vec2d(10,0));
    	REQUIRE(gcodegen.origin() == Vec2d(10, 0));
    }
	WHEN("set_origin to (10,0) and translate by (5, 5)") {
		gcodegen.set_origin(Vec2d(10,0));
		gcodegen.set_origin(gcodegen.origin() + Vec2d(5, 5));
		THEN("origin returns reference to point") {
    		REQUIRE(gcodegen.origin() == Vec2d(15,5));
    	}
    }
}


TEST_CASE("Wiping speeds", "[GCode]") {

    TestConfig config;
    config.print.items.opt("wipe").set(true);
    config.print.items.opt("retract_layer_change").set(false);

    bool have_wipe = false;
    std::vector<double> retract_speeds;
    bool extruded_on_this_layer = false;
    bool wiping_on_new_layer = false;

	GCodeReader parser;
    std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.travel() && line.dist_Z(self) != 0) {
            extruded_on_this_layer = false;
        } else if (line.extruding(self) && line.dist_XY(self) > 0) {
            extruded_on_this_layer = true;
        } else if (line.retracting(self) && line.dist_XY(self) > 0) {
            have_wipe = true;
            wiping_on_new_layer = !extruded_on_this_layer;
            const double f = line.has_f() ? line.f() : self.f();
            double move_time = line.dist_XY(self) / f;
            retract_speeds.emplace_back(std::abs(line.dist_E(self)) / move_time);
        }
    });
    CHECK(have_wipe);
    double expected_retract_speed = config.print.items.opt("retract_speed").get<double>() * 60;
    for (const double retract_speed : retract_speeds) {
        INFO("Wipe moves don\'t retract faster than configured speed");
        CHECK(retract_speed < expected_retract_speed);
    }
    INFO("No wiping after layer change");
    CHECK(!wiping_on_new_layer);
}

bool has_moves_below_z_offset(const TestConfig& config) {
	GCodeReader parser;
    std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);

    unsigned moves_below_z_offset{};
    double configured_offset = config.printer.items.opt("z_offset").get<double>();
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.travel() && line.has_z() && line.z() < configured_offset) {
            moves_below_z_offset++;
        }
    });
    return moves_below_z_offset > 0;
}

TEST_CASE("Z moves with offset", "[GCode]") {
    TestConfig config;
    config.printer.items.opt("z_offset").set(5.0);
    config.printer.items.opt("start_gcode").set("");

    INFO("No lift");
    CHECK(!has_moves_below_z_offset(config));

    config.print.items.opt("retract_lift").set(3.0);
    INFO("Lift < z offset");
    CHECK(!has_moves_below_z_offset(config));

    config.print.items.opt("retract_lift").set(6.0);
    INFO("Lift > z offset");
    CHECK(!has_moves_below_z_offset(config));
}

std::optional<double> parse_axis(const std::string& line, const std::string& axis) {
    std::smatch matches;
    if (std::regex_search(line, matches, std::regex{axis + "(\\d+)"})) {
        std::string matchedValue = matches[1].str();
        return std::stod(matchedValue);
    }
    return std::nullopt;
}

/**
* This tests the following behavior:
* - complete objects does not crash
* - no hard-coded "E" are generated
* - Z moves are correctly generated for both objects
* - no travel moves go outside skirt
* - temperatures are set correctly
*/
TEST_CASE("Extrusion, travels, temperatures", "[GCode]") {
    TestConfig config;
    config.print.items.opt("gcode_comments").set(true);
    config.print.items.opt("complete_objects").set(true );
    config.printer.items.opt("start_gcode").set("");
    config.print.items.opt("layer_height").set(0.4);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.4});
    config.filament.at(0).items.opt("temperature").set(200);
    config.filament.at(0).items.opt("first_layer_temperature").set(210);
    config.print.items.opt("retract_length").set(0.0);

    std::vector<double> z_moves;
    Points travel_moves;
    Points extrusions;
    std::vector<double> temps;

	GCodeReader parser;

    Print print;
    Domain::Model model;
    Test::init_print({TestMesh::cube_20x20x20}, print, model, config, 2);
    std::string gcode = Test::gcode(print);

    if constexpr (debug_files) {
        std::ofstream gcode_file{"sequential_print.gcode"};
        gcode_file << gcode;
    }

    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.has_z() && std::abs(line.dist_Z(self)) > 0) {
            z_moves.emplace_back(line.z());
        }
        if (line.has_x() || line.has_y()) {
            if (line.extruding(self)) {
                extrusions.emplace_back(scaled(line.x()), scaled(line.y()));
            } else if (!extrusions.empty()){ // skip initial travel move to first skirt point
                travel_moves.emplace_back(scaled(line.x()), scaled(line.y()));
            }
        } else if (line.cmd_is("M104") || line.cmd_is("M109")) {
            const std::optional<double> parsed_temperature = parse_axis(line.raw(), "S");
            if (!parsed_temperature) {
                FAIL("Failed to parse temperature!");
            }
            if (temps.empty() || temps.back() != parsed_temperature) {
                temps.emplace_back(*parsed_temperature);
            }
        }
    });

    // Remove last travel_moves returning to origin
    if (travel_moves.back().x() == 0 && travel_moves.back().y() == 0) {
        travel_moves.pop_back();
    }

    const unsigned layer_count = 20 / 0.4;
    INFO("Complete_objects generates the correct number of Z moves.");
    CHECK(z_moves.size() == layer_count * 2);
    auto first_moves = std::span{z_moves}.subspan(0, layer_count);
    auto second_moves = std::span{z_moves}.subspan(layer_count);

    CHECK( std::vector(first_moves.begin(), first_moves.end()) == std::vector(second_moves.begin(), second_moves.end()));
    const Polygon convex_hull{Geometry::convex_hull(extrusions)};
    INFO("All travel moves happen within skirt.");
    for (const Point& travel_move : travel_moves) {
        CHECK(Slic3r::Biz::Algorithms::Polygon::contains(convex_hull, travel_move));
    }
    INFO("Expected temperature changes");
    CHECK(temps == std::vector<double>{210, 200, 210, 200, 0});
}

std::optional<float> parse_option_from_gcode(
    const std::string& key,
    const std::string& gcode
) {
    std::regex re("; " + key + R"(.*= (\d+(\.\d+)?))");
    std::smatch match;
    if (!std::regex_search(gcode, match, re)) {
        return std::nullopt;
    }
    return boost::lexical_cast<float>(match[1].str());
}


TEST_CASE("Used filament", "[GCode]") {
    TestConfig config1;
    config1.print.items.opt("retract_length").set(0.0);
    config1.printer.items.opt("use_relative_e_distances").set(true);
    config1.printer.items.opt("layer_gcode").set("G92 E0\n");
    Print print1;
    Domain::Model model1;
    Test::init_print({TestMesh::cube_20x20x20}, print1, model1, config1);
    std::string gcode1{Test::gcode(print1)};

    TestConfig config2;
    config2.print.items.opt("retract_length").set(999.0);
    config2.printer.items.opt("use_relative_e_distances").set(true);
    config2.printer.items.opt("layer_gcode").set("G92 E0\n");
    Print print2;
    Domain::Model model2;
    Test::init_print({TestMesh::cube_20x20x20}, print2, model2, config2);
    std::string gcode2{Test::gcode(print2)};

    INFO("Final retraction is not considered in total used filament");
    const auto total_used_filament1{parse_option_from_gcode("total filament used \\[g\\]", gcode1)};
    const auto total_used_filament2{parse_option_from_gcode("total filament used", gcode2)};
    REQUIRE(total_used_filament1);
    REQUIRE(total_used_filament2);
    REQUIRE(total_used_filament1 == total_used_filament2);
}

void check_m73s(Print& print){
    std::vector<double> percent{};
    bool got_100 = false;
    bool extruding_after_100 = 0;

	GCodeReader parser;
    std::string gcode = Slic3r::Test::gcode(print);
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {

        if (line.cmd_is("M73")) {
            std::optional<double> p = parse_axis(line.raw(), "P");
            if (!p) {
                FAIL("Failed to parse percent");
            }
            percent.emplace_back(*p);
            got_100 = p == Approx(100);
        }
        if (line.extruding(self) && got_100) {
            extruding_after_100 = true;
        }
    });
    INFO("M73 is never given more than 100%");
    for (const double value : percent) {
        CHECK(value <= 100);
    }
    INFO("No extrusions after M73 P100.");
    CHECK(!extruding_after_100);
}


TEST_CASE("M73s have correct percent values", "[GCode]") {
    TestConfig config;

    SECTION("Single object") {
        config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfSailfish);
        config.print.items.opt("raft_layers").set(3);

        Print print;
        Domain::Model model;
        Test::init_print({TestMesh::cube_20x20x20}, print, model, config);
        check_m73s(print);
    }

    SECTION("Two copies of single object") {
        config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfSailfish);
        Print print;
        Domain::Model model;

        Test::init_print({TestMesh::cube_20x20x20}, print, model, config, 2);
        check_m73s(print);

        if constexpr (debug_files) {
            std::ofstream gcode_file{"M73_2_copies.gcode"};
            gcode_file << Test::gcode(print);
        }
    }

    SECTION("Two objects") {
        config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfSailfish);
        Print print;
        Domain::Model model;
        Test::init_print({TestMesh::cube_20x20x20, TestMesh::cube_20x20x20}, print, model, config);
        check_m73s(print);
    }

    SECTION("One layer object") {
        config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfSailfish);
        Print print;
        Domain::Model model;
        Domain::TriangleMesh test_mesh{mesh(TestMesh::cube_20x20x20)};
        const auto layer_height = static_cast<float>(config.print.items.opt("layer_height").get<double>());
        test_mesh.scale(Vec3f{1.0F, 1.0F, layer_height/20.0F});
        Test::init_print({test_mesh}, print, model, config);
        check_m73s(print);

        if constexpr (debug_files) {
            std::ofstream gcode_file{"M73_one_layer.gcode"};
            gcode_file << Test::gcode(print);
        }
    }
}


TEST_CASE("M201 for acceleation reset", "[GCode]") {
    TestConfig config;
    config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfRepetier);
    config.print.items.opt("default_acceleration").set(1337.0);

	GCodeReader parser;
    std::string gcode = Slic3r::Test::slice({TestMesh::cube_with_hole}, config);

    bool has_accel = false;
    bool has_m204 = false;

    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.cmd_is("M201") && line.has_x() && line.has_y()) {
            if (line.x() == 1337 && line.y() == 1337) {
                has_accel = true;
            }
        }
        if (line.cmd_is("M204") && line.raw().find('S') != std::string::npos) {
            has_m204 = true;
        }
    });

    INFO("M201 is generated for repetier firmware.");
    CHECK(has_accel);
    INFO("M204 is not generated for repetier firmware");
    CHECK(!has_m204);
}

namespace {
std::vector<int> collect_emitted_travel_accelerations(const std::string& gcode)
{
    std::vector<int> emitted_travel_accelerations;

    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&emitted_travel_accelerations](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            int travel_acceleration = 0;
            if (line.cmd_is("M204") && line.has_value('T', travel_acceleration)) {
                emitted_travel_accelerations.emplace_back(travel_acceleration);
            }
        }
    );

    return emitted_travel_accelerations;
}
} // namespace

TEST_CASE(
    "Travel short distance acceleration is not emitted when travel acceleration is disabled",
    "[GCode]"
)
{
    constexpr int travel_short_distance_acceleration = 250;

    TestConfig config;
    config.printer.items.opt("gcode_flavor").set(Domain::GCodeFlavor::gcfMarlinFirmware);
    config.print.items.opt("retract_before_travel").set(5.0);
    config.print.items.opt("travel_short_distance_acceleration")
        .set(static_cast<double>(travel_short_distance_acceleration));

    WHEN("travel acceleration is enabled")
    {
        config.print.items.opt("travel_acceleration").set(1000.0);

        const std::vector<int> emitted_travel_accelerations{
            collect_emitted_travel_accelerations(slice({TestMesh::cube_with_hole}, config))
        };

        THEN("travel short distance acceleration is emitted")
        {
            CHECK(
                std::ranges::find(emitted_travel_accelerations, travel_short_distance_acceleration)
                != emitted_travel_accelerations.end()
            );
        }
    }

    WHEN("travel acceleration is disabled")
    {
        config.print.items.opt("travel_acceleration").set(0.0);

        const std::vector<int> emitted_travel_accelerations{
            collect_emitted_travel_accelerations(slice({TestMesh::cube_with_hole}, config))
        };

        THEN("travel short distance acceleration is never emitted")
        {
            CHECK(
                std::ranges::find(emitted_travel_accelerations, travel_short_distance_acceleration)
                == emitted_travel_accelerations.end()
            );
        }
    }
}

namespace {
// Returns the highest volumetric flow (mm^3/s of filament fed into the hot end) of the extrusions in @p gcode
// longer than 0.5 mm, of the roles @p roles (all roles if empty) and above the height @p min_z.
double max_volumetric_flow(
    const std::string &gcode, const double filament_diameter, const std::set<std::string> &roles = {},
    const double min_z = 0.
) {
    const double filament_area{std::numbers::pi * filament_diameter * filament_diameter / 4.};
    double result{0.};
    std::string role;
    GCodeReader parser;
    parser.parse_buffer(gcode, [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:")) {
            role = std::string(comment.substr(5));
        } else if (line.extruding(self) && line.dist_XY(self) > 0.5 && self.z() > min_z + EPSILON
                   && (roles.empty() || roles.contains(role))) {
            const double mm3_per_mm{line.dist_E(self) * filament_area / line.dist_XY(self)};
            result = std::max(result, mm3_per_mm * line.new_F(self) / 60.);
        }
    });
    return result;
}
} // namespace

TEST_CASE("The max volumetric speed limits the flow including the extrusion multiplier", "[GCode]")
{
    constexpr double volumetric_cap{2.};
    constexpr double tolerance{1.01};
    TestConfig config;
    const double filament_diameter{config.filament.at(0).items.opt("filament_diameter").get<double>()};

    SECTION("Filament max volumetric speed")
    {
        config.filament.at(0).items.opt("filament_max_volumetric_speed").set(volumetric_cap);
    }
    SECTION("Print max volumetric speed")
    {
        config.print.items.opt("max_volumetric_speed").set(volumetric_cap);
    }
    // The roles and layers measured: all, or only those printed at the automatic speed.
    std::set<std::string> roles;
    double min_z{0.};
    SECTION("Print max volumetric speed with the automatic speed")
    {
        config.print.items.opt("max_volumetric_speed").set(volumetric_cap);
        config.print.items.opt("perimeter_speed").set(0.);
        config.print.items.opt("infill_speed").set(0.);
        // The other roles have speeds of their own, which only the final cap limits, and the first
        // layer has speeds of its own.
        roles = {"Perimeter", "Internal infill"};
        min_z = config.print.items.opt("first_layer_height").get<FloatOrPercentage>().float_value();
    }

    // A multiplier above 1 checks that the cap is not exceeded. A multiplier below 1 checks that the
    // cap is still reached, also by the automatic speed, which the final cap does not raise.
    for (const double extrusion_multiplier : {1., 1.5, 0.8}) {
        INFO("Extrusion multiplier " << extrusion_multiplier);
        config.filament.at(0).items.opt("extrusion_multiplier").set(extrusion_multiplier);
        const double flow{
            max_volumetric_flow(slice({TestMesh::cube_20x20x20}, config), filament_diameter, roles, min_z)
        };
        CHECK(flow <= volumetric_cap * tolerance);
        // The cap is reached, otherwise the test would not test anything.
        CHECK(flow >= volumetric_cap * 0.9);
    }
}

namespace {
// Feed rates (mm/min) of the extrusions above the first layer, by the extrusion role.
std::map<std::string, std::set<double>> feed_rates_above_first_layer(
    const std::string &gcode, const double first_layer_height
) {
    std::map<std::string, std::set<double>> result;
    std::string role;
    GCodeReader parser;
    parser.parse_buffer(gcode, [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:")) {
            role = std::string(comment.substr(5));
        } else if (line.extruding(self) && line.dist_XY(self) > 0 && self.z() > first_layer_height + EPSILON) {
            result[role].insert(line.new_F(self));
        }
    });
    return result;
}
} // namespace

TEST_CASE("The small perimeter speed does not speed up a slower perimeter", "[GCode]")
{
    TestConfig config;
    // to prevent speeds from being altered
    config.filament.at(0).items.opt("cooling").set(false);
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("perimeter_speed").set(60.0);
    config.print.items.opt("small_perimeter_speed").set(FloatOrPercentage{45.0});
    // to prevent speeds from being capped
    config.print.items.opt("max_volumetric_speed").set(0.);
    config.filament.at(0).items.opt("filament_max_volumetric_speed").set(0.);
    const double first_layer_height{config.print.items.opt("first_layer_height").get<FloatOrPercentage>().float_value()};

    SECTION("An external perimeter slower than the small perimeter speed keeps its speed")
    {
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{20.0});
        // All loops of a 5 mm cube are small perimeters.
        const auto feed_rates{feed_rates_above_first_layer(
            slice({Biz::Algorithms::TriangleMesh::make_cube(5., 5., 3.)}, config), first_layer_height
        )};
        CHECK(feed_rates.at("External perimeter") == std::set<double>{20. * 60.});
        INFO("The faster perimeter is slowed down to the small perimeter speed.");
        CHECK(feed_rates.at("Perimeter") == std::set<double>{45. * 60.});
    }
    SECTION("An external perimeter faster than the small perimeter speed is slowed down")
    {
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{50.0});
        const auto feed_rates{feed_rates_above_first_layer(
            slice({Biz::Algorithms::TriangleMesh::make_cube(5., 5., 3.)}, config), first_layer_height
        )};
        CHECK(feed_rates.at("External perimeter") == std::set<double>{45. * 60.});
        CHECK(feed_rates.at("Perimeter") == std::set<double>{45. * 60.});
    }
    SECTION("An automatic small perimeter speed does not speed up a slower perimeter")
    {
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{20.0});
        config.print.items.opt("small_perimeter_speed").set(FloatOrPercentage{0.0});
        const auto feed_rates{feed_rates_above_first_layer(
            slice({Biz::Algorithms::TriangleMesh::make_cube(5., 5., 3.)}, config), first_layer_height
        )};
        CHECK(feed_rates.at("External perimeter") == std::set<double>{20. * 60.});
        CHECK(*feed_rates.at("Perimeter").rbegin() <= 60. * 60. + EPSILON);
    }
    SECTION("An automatic role speed limits the small perimeter speed")
    {
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{20.0});
        config.print.items.opt("perimeter_speed").set(0.);
        // The automatic speed is at most the max print speed, below the small perimeter speed.
        config.print.items.opt("max_print_speed").set(30.);
        const auto feed_rates{feed_rates_above_first_layer(
            slice({Biz::Algorithms::TriangleMesh::make_cube(5., 5., 3.)}, config), first_layer_height
        )};
        CHECK(feed_rates.at("External perimeter") == std::set<double>{20. * 60.});
        CHECK(*feed_rates.at("Perimeter").rbegin() <= 30. * 60. + EPSILON);
    }
    SECTION("A perimeter which is not small keeps the speed of its role")
    {
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{20.0});
        const auto feed_rates{
            feed_rates_above_first_layer(slice({TestMesh::cube_20x20x20}, config), first_layer_height)
        };
        CHECK(feed_rates.at("External perimeter") == std::set<double>{20. * 60.});
        CHECK(feed_rates.at("Perimeter") == std::set<double>{60. * 60.});
    }
}

TEST_CASE("The scarf seam ramps the flow down to the end of the clipped loop", "[GCode][Scarf]")
{
    TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("scarf_seam_placement").set(Domain::ScarfSeamPlacement::everywhere);
    // The default seam gap clips the end of each loop.
    config.print.items.opt("seam_gap_distance").set(FloatOrPercentage{Domain::Percentage{15.}});
    const auto arc_fitting =
        GENERATE(Domain::ArcFittingType::Disabled, Domain::ArcFittingType::EmitCenter);
    config.print.items.opt("arc_fitting").set(arc_fitting);
    INFO("arc fitting " << int(arc_fitting));

    const std::string gcode{slice(
        {Domain::TriangleMesh{
            Biz::Algorithms::TriangleMesh::its_make_cylinder(15., 3., 2. * std::numbers::pi / 128.)
        }},
        config
    )};

    // E per mm of the moves of each external perimeter loop, which ends with a travel or a retract.
    std::vector<std::vector<double>> loops;
    std::string role;
    bool in_loop{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:")) {
                role    = std::string(comment.substr(5));
                in_loop = false;
            } else if (line.extruding(self)
                       && line.dist_XY(self) > 0
                       && role == "External perimeter") {
                if (!in_loop)
                    loops.emplace_back();
                loops.back().push_back(line.dist_E(self) / line.dist_XY(self));
                in_loop = true;
            } else if (line.dist_XY(self) > 0 || line.dist_E(self) < 0) {
                in_loop = false;
            }
        }
    );

    int ramped_loops{0};
    for (const std::vector<double>& loop : loops) {
        if (loop.size() < 3)
            continue;
        std::vector<double> sorted{loop};
        std::sort(sorted.begin(), sorted.end());
        const double nominal{sorted[sorted.size() / 2]};
        // A scarf loop ramps the flow down towards its end.
        if (loop[loop.size() - 2] > 0.5 * nominal)
            continue;
        ++ramped_loops;
        INFO(
            "loop "
            << ramped_loops
            << ": the last two moves extrude "
            << loop[loop.size() - 2] / nominal
            << " and "
            << loop.back() / nominal
            << " of the nominal E per mm"
        );
        CHECK(loop.back() <= 0.5 * nominal);
    }
    CHECK(ramped_loops > 0);
}

TEST_CASE("No move leaves a scarf loop below the layer height", "[GCode][Scarf]")
{
    TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("scarf_seam_placement").set(Domain::ScarfSeamPlacement::everywhere);
    const auto seam_gap =
        GENERATE(FloatOrPercentage{-0.2}, FloatOrPercentage{Domain::Percentage{15.}});
    config.print.items.opt("seam_gap_distance").set(seam_gap);
    const bool wipe = GENERATE(false, true);
    config.print.items.opt("wipe").set(wipe);
    INFO("seam gap " << (seam_gap.is_percentage() ? "15 %" : "-0.2 mm") << ", wipe " << wipe);

    const std::string gcode{slice(
        {Domain::TriangleMesh{
            Biz::Algorithms::TriangleMesh::its_make_cylinder(15., 3., 2. * std::numbers::pi / 128.)
        }},
        config
    )};

    // The scarf starts below the layer height and rises along the loop, so the loop must end at the
    // layer height: a travel or a wipe that starts lower would drag the nozzle through the layer.
    double layer_z{0.};
    std::optional<double> extrusion_layer_z;
    int moves_after_extrusion{0};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (const std::string_view comment = line.comment(); comment.starts_with("Z:")) {
                layer_z = std::stod(std::string(comment.substr(2)));
            } else if (line.extruding(self) && line.dist_XY(self) > 0) {
                extrusion_layer_z = layer_z;
            } else if (line.dist_XY(self) > 0 && extrusion_layer_z) {
                ++moves_after_extrusion;
                INFO(
                    "line "
                    << line.raw()
                    << " starts at z "
                    << self.z()
                    << " after a layer at z "
                    << *extrusion_layer_z
                );
                CHECK(self.z() >= *extrusion_layer_z - EPSILON);
            }
        }
    );
    CHECK(moves_after_extrusion > 0);
}

TEST_CASE("A negative seam gap continues the scarf loop where it ends", "[GCode][Scarf]")
{
    TestConfig config;
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("fill_density").set(Domain::Percentage{0});
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("scarf_seam_placement").set(Domain::ScarfSeamPlacement::everywhere);
    // 0: a scarf of the default length, 1: a scarf along the entire loop, 2: a short scarf starting
    // at half of the layer height, 3: a scarf along the entire loop with a gap longer than the first
    // step of its ramp.
    const int scarf = GENERATE(0, 1, 2, 3);
    const double seam_gap{scarf == 3 ? -1. : -0.2};
    config.print.items.opt("seam_gap_distance").set(FloatOrPercentage{seam_gap});
    if (scarf == 1 || scarf == 3) {
        config.print.items.opt("scarf_seam_entire_loop").set(true);
    } else if (scarf == 2) {
        config.print.items.opt("scarf_seam_length").set(5.);
        config.print.items.opt("scarf_seam_start_height").set(Domain::Percentage{50.});
    }
    const auto arc_fitting =
        GENERATE(Domain::ArcFittingType::Disabled, Domain::ArcFittingType::EmitCenter);
    config.print.items.opt("arc_fitting").set(arc_fitting);
    const bool wipe = GENERATE(false, true);
    config.print.items.opt("wipe").set(wipe);
    INFO("scarf " << scarf << ", arc fitting " << int(arc_fitting) << ", wipe " << wipe);

    const std::string gcode{slice(
        {Domain::TriangleMesh{
            Biz::Algorithms::TriangleMesh::its_make_cylinder(15., 3., 2. * std::numbers::pi / 128.)
        }},
        config
    )};

    // A line, or an arc around a center.
    struct Move
    {
        Vec2d from;
        Vec2d to;
        std::optional<Vec2d> center;
        bool ccw;
        double from_z;
        double to_z;
        // The scarf ramp up moves in Z, the rest of the loop does not.
        bool has_z;
        double e;
        // A retract or a move without extrusion came before this move.
        bool interrupted;
        std::string raw;

        // The angle of a point from the start of the arc, in the direction of the arc.
        double angle_to(const Vec2d& point) const
        {
            const Vec2d a{from - *center};
            const Vec2d b{point - *center};
            double angle{std::atan2(a.x() * b.y() - a.y() * b.x(), a.dot(b))};
            if (!ccw)
                angle = -angle;
            return angle < 0. ? angle + 2. * std::numbers::pi : angle;
        }

        double length() const
        {
            return center ? angle_to(to) * (from - *center).norm() : (to - from).norm();
        }

        double e_per_mm() const
        {
            return e / length();
        }

        // The position of a point along the move from 0 to 1, if the point lies on the move.
        std::optional<double> position(const Vec2d& point) const
        {
            if (center) {
                if (std::abs((point - *center).norm() - (from - *center).norm()) > 0.01)
                    return std::nullopt;
                const double sweep{angle_to(to)};
                const double angle{angle_to(point)};
                return angle <= sweep + 1e-3 ?
                    std::optional{std::min(angle / sweep, 1.)} :
                    std::nullopt;
            }
            const Vec2d v{to - from};
            const double t{std::clamp((point - from).dot(v) / v.squaredNorm(), 0., 1.)};
            return (from + t * v - point).norm() < 0.01 ? std::optional{t} : std::nullopt;
        }
    };

    // The external perimeter moves of each layer, and the Z of the travel and wipe moves that leave
    // the layer after its last external perimeter move.
    std::map<double, std::vector<Move>> layers;
    std::map<double, std::vector<double>> moves_after_loop_z;
    double layer_z{0.};
    std::string role;
    bool interrupted{false};
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const bool arc{line.cmd_is("G2") || line.cmd_is("G3")};
            if (const std::string_view comment = line.comment(); comment.starts_with("Z:")) {
                layer_z = std::stod(std::string(comment.substr(2)));
            } else if (comment.starts_with("TYPE:")) {
                role = std::string(comment.substr(5));
            } else if ((line.cmd_is("G1") || arc)
                       && line.has_e()
                       && line.dist_E(self) >= 0
                       && line.dist_XY(self) > 0)
            {
                // A move of the loop. The end of the scarf ramp down extrudes nothing.
                if (role == "External perimeter") {
                    const Vec2d from{self.x(), self.y()};
                    std::optional<Vec2d> center;
                    if (float i{0.f}, j{0.f};
                        arc && line.has_value('I', i) && line.has_value('J', j))
                        center = from + Vec2d{i, j};
                    REQUIRE(arc == center.has_value());
                    layers[layer_z].push_back(
                        Move{
                            from,
                            Vec2d{line.new_X(self), line.new_Y(self)},
                            center,
                            line.cmd_is("G3"),
                            self.z(),
                            line.new_Z(self),
                            line.has_z(),
                            line.dist_E(self),
                            interrupted,
                            line.raw()
                        }
                    );
                    moves_after_loop_z[layer_z].clear();
                }
                interrupted = false;
            } else if (line.retracting(self) || line.dist_E(self) < 0 || line.dist_XY(self) > 0) {
                interrupted = true;
                if (line.dist_XY(self) > 0 && layers.count(layer_z) > 0)
                    moves_after_loop_z[layer_z].push_back(self.z());
            }
        }
    );

    // The move that the loop printed through a point, and the Z there.
    const auto printed_at =
        [](std::span<const Move> loop, const Vec2d& point) -> std::optional<std::pair<Move, double>>
    {
        for (const Move& move : loop)
            if (const std::optional<double> t{move.position(point)})
                return std::pair{move, move.from_z + *t * (move.to_z - move.from_z)};
        return std::nullopt;
    };

    int scarf_loops{0};
    for (const auto& [z, moves] : layers) {
        // A scarf loop starts below the layer height.
        if (moves.empty() || moves.front().from_z > z - 0.01)
            continue;
        ++scarf_loops;
        INFO("layer at z " << z);
        // The loop ramps up from below the layer height to the layer height, goes around and then
        // ramps the flow down along the scarf again, to the point where the ramp up ended. The
        // moves after the end of the ramp down are the extension.
        const auto after_ramp_up{
            std::find_if(moves.begin(), moves.end(), [](const Move& move) { return !move.has_z; })
        };
        REQUIRE(after_ramp_up != moves.begin());
        const auto ramp_up_end{std::prev(after_ramp_up)};
        REQUIRE(ramp_up_end->to_z == Approx(z).margin(EPSILON));
        // The G-code repeats the coordinates of a point exactly.
        const auto ramp_down_end{std::find_if(
            after_ramp_up,
            moves.end(),
            [&](const Move& move) { return (move.to - ramp_up_end->to).norm() < EPSILON; }
        )};
        REQUIRE(ramp_down_end != moves.end());
        // What the loop printed after its ramp up, up to the end of the ramp down.
        const std::span<const Move> after_ramp_up_moves{after_ramp_up, std::next(ramp_down_end)};
        const std::span<const Move> extension{std::next(ramp_down_end), moves.end()};
        REQUIRE(!extension.empty());

        double extension_length{0.};
        for (const Move& move : extension) {
            INFO("extension move " << move.raw);
            extension_length += move.length();
            CHECK_FALSE(move.interrupted);
            const auto printed{printed_at(after_ramp_up_moves, move.to)};
            REQUIRE(printed);
            INFO("the loop printed " << printed->first.raw);
            CHECK(move.to_z == Approx(printed->second).margin(0.01));
            CHECK(move.e_per_mm() == Approx(printed->first.e_per_mm()).epsilon(0.05));
        }
        CHECK(extension_length == Approx(-seam_gap).margin(0.01));
        for (const double move_z : moves_after_loop_z[z])
            CHECK(move_z >= z - EPSILON);
    }
    CHECK(scarf_loops > 0);
}
