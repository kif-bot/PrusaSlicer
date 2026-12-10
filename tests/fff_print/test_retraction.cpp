/**
 * Ported from t/retraction.t
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "libslic3r/GCode/GCodeWriter.hpp"
#include <Slic3r/Biz/GCodeReader/GCodeReader.hpp>

#include "test_data.hpp"
#include <regex>
#include <fstream>

using namespace Slic3r;
using namespace Test;
using namespace Catch;
using Biz::GCodeReader::GCodeReader;
using Domain::FloatOrPercentage;
using Domain::Percentage;

constexpr bool debug_files {false};

void check_gcode(std::initializer_list<TestMesh> meshes, const TestConfig& config, const unsigned duplicate) {
    constexpr std::size_t tools_count = 4;
    std::size_t tool = 0;
    std::array<unsigned, tools_count> toolchange_count{0}; // Track first usages so that we don't expect retract_length_toolchange when extruders are used for the first time
    std::array<bool, tools_count> retracted{false};
    std::array<double, tools_count> retracted_length{0};
    bool lifted = false;
    double lift_dist = 0; // Track lifted distance for toolchanges and extruders with different retract_lift values
    bool changed_tool = false;
    bool wait_for_toolchange = false;

    Print print;
    Domain::Model model;
    Test::init_print({TestMesh::cube_20x20x20}, print, model, config, duplicate);
    std::string gcode = Test::gcode(print);

    if constexpr(debug_files) {
        static int count{0};
        std::ofstream file{"check_gcode_" + std::to_string(count++) + ".gcode"};
        file << gcode;
    }

	GCodeReader parser;
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        std::regex regex{"^T(\\d+)"};
        std::smatch matches;
        std::string cmd{line.cmd()};
        if (std::regex_match(cmd, matches, regex)) {
            tool = std::stoul(matches[1].str());
            changed_tool = true;
            wait_for_toolchange = false;
            toolchange_count[tool]++;
        } else if (std::regex_match(cmd, std::regex{"^G[01]$"}) && !line.has(Z)) { // ignore lift taking place after retraction
            INFO("Toolchange must not happen right after retraction.");
            CHECK(!wait_for_toolchange);
        }

        auto get_tool_value_double{[&](const std::string& key) {
            std::optional<Domain::ConfigItem> override{config.tool.at(tool).overrides.get(key)};
            if (override) {
                return override->get<double>();
            }
            return config.print.items.opt(key).get<double>();
        }};

        const double retract_length = get_tool_value_double("retract_length");
        const double retract_before_travel = get_tool_value_double("retract_before_travel");
        const double retract_length_toolchange = get_tool_value_double("retract_length_toolchange");
        const double retract_restart_extra = get_tool_value_double("retract_restart_extra");
        const double retract_restart_extra_toolchange = get_tool_value_double("retract_restart_extra_toolchange");

        const double travel_speed = config.print.items.opt("travel_speed").get<double>();

        const double feedrate = line.has_f() ? line.f() : self.f();

        if (line.dist_Z(self) != 0) {
            // lift move or lift + change layer
            const double retract_lift = get_tool_value_double("retract_lift");
            if (
                line.dist_Z(self) == Approx(retract_lift)
                || (
                    line.dist_Z(self) == Approx(config.print.items.opt("layer_height").get<double>() + retract_lift)
                    && retract_lift > 0
                )
            ) {
                INFO("Only lift while retracted");
                CHECK(retracted[tool]);
                INFO("No double lift");
                CHECK(!lifted);
                lifted = true;
                lift_dist = line.dist_Z(self);
            }
            if (line.dist_Z(self) < 0) {
                INFO("Must be lifted before going down.");
                CHECK(lifted);
                INFO("Going down by the same amount of the lift or by the amount needed to get to next layer");
                CHECK((
                    line.dist_Z(self) == Approx(-lift_dist)
                    || line.dist_Z(self) == Approx(-lift_dist + config.print.items.opt("layer_height").get<double>())
                ));
                lift_dist = 0;
                lifted = false;
            }
            const double travel_speed_z = config.print.items.opt("travel_speed_z").get<double>();
            if (travel_speed_z) {
                Vec3d move{line.dist_X(self), line.dist_Y(self), line.dist_Z(self)};
                const double move_u_z = move.z() / move.norm();
                const double travel_speed_ = std::abs(travel_speed_z / move_u_z);
                INFO("move Z feedrate Z component is less than or equal to travel_speed_z");
                CHECK(feedrate * std::abs(move_u_z) <= Approx(travel_speed_z * 60).epsilon(GCodeFormatter::XYZ_EPSILON));
                if (travel_speed_ < travel_speed) {
                    INFO("move Z at travel speed Z");
                    CHECK(feedrate == Approx(travel_speed_ * 60).epsilon(GCodeFormatter::XYZ_EPSILON));
                    INFO("move Z feedrate Z component is equal to travel_speed_z");
                    CHECK(feedrate * std::abs(move_u_z) == Approx(travel_speed_z * 60).epsilon(GCodeFormatter::XYZ_EPSILON));
                } else {
                    INFO("move Z at travel speed");
                    CHECK(feedrate == Approx(travel_speed * 60).epsilon(GCodeFormatter::XYZ_EPSILON));
                }
            } else {
                INFO("move Z at travel speed");
                CHECK(feedrate == Approx(travel_speed * 60).epsilon(GCodeFormatter::XYZ_EPSILON));
            }
        }
        if (line.retracting(self)) {
            retracted[tool] = true;
            retracted_length[tool] += -line.dist_E(self);
            if (retracted_length[tool] == Approx(retract_length)) {
                // okay
            } else if (retracted_length[tool] == Approx(retract_length_toolchange)) {
                wait_for_toolchange = true;
            } else {
                INFO("Not retracted by the correct amount.");
                CHECK(false);
            }
        }
        if (line.extruding(self)) {
            INFO("Only extruding while not lifted");
            CHECK(!lifted);
            if (retracted[tool]) {
                double expected_amount = retracted_length[tool] + retract_restart_extra;
                if (changed_tool && toolchange_count[tool] > 1) {
                    expected_amount = retract_length_toolchange + retract_restart_extra_toolchange;
                    changed_tool = false;
                }
                INFO("Unretracted by the correct amount");
                REQUIRE(line.dist_E(self) == Approx(expected_amount));
                retracted[tool] = false;
                retracted_length[tool] = 0;
            }
        }
        if (line.travel() && line.dist_XY(self) >= retract_before_travel) {
            INFO("Retracted before long travel move");
            CHECK(retracted[tool]);
        }
    });
}

void test_slicing(std::initializer_list<TestMesh> meshes, TestConfig& config, const unsigned duplicate = 1) {
    SECTION("Retraction") {
        check_gcode(meshes, config, duplicate);
    }

    SECTION("Restart extra length") {
        for (auto& tool : config.tool) {
            tool.overrides.set("retract_restart_extra", 1.0);
        }
        check_gcode(meshes, config, duplicate);
    }

    SECTION("Retract_lift") {
        config.tool.at(0).overrides.set("retract_lift", 1.0);
        config.tool.at(1).overrides.set("retract_lift", 2.0);
        check_gcode(meshes, config, duplicate);
    }
}

TEST_CASE("Slicing with retraction and lifting", "[retraction]") {
    TestConfig config{4, 0.6};

    config.print.items.opt("first_layer_height").set(FloatOrPercentage{Percentage{100}});
    config.printer.items.opt("start_gcode").set("");
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.5);
    config.print.items.opt("retract_before_travel").set(3.0);
    config.print.items.opt("retract_layer_change").set(true);

    SECTION("Standard run") {
        test_slicing({TestMesh::cube_20x20x20}, config);
    }
    SECTION("With duplicate cube") {
        test_slicing({TestMesh::cube_20x20x20}, config, 2);
    }
    SECTION("Dual extruder with multiple skirt layers") {
        config.print.items.opt("infill_extruder").set(2);
        config.print.items.opt("skirts").set(4);
        config.print.items.opt("skirt_height").set(3);
        test_slicing({TestMesh::cube_20x20x20}, config);
    }
}

TEST_CASE("Slicing with retraction and lifting with travel_speed_z=10", "[retraction]") {
    TestConfig config{4, 0.6};

    config.print.items.opt("first_layer_height").set(FloatOrPercentage{Percentage{100}});
    config.printer.items.opt("start_gcode").set("");
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
    config.print.items.opt("travel_speed").set(600.0);
    config.print.items.opt("travel_speed_z").set(10.0);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);

    config.print.items.opt("retract_length").set(1.5);
    config.print.items.opt("retract_before_travel").set(3.0);
    config.print.items.opt("retract_layer_change").set(true);

    SECTION("Standard run") {
        test_slicing({TestMesh::cube_20x20x20}, config);
    }
    SECTION("With duplicate cube") {
        test_slicing({TestMesh::cube_20x20x20}, config, 2);
    }
    SECTION("Dual extruder with multiple skirt layers") {
        config.print.items.opt("infill_extruder").set(2);
        config.print.items.opt("skirts").set(4);
        config.print.items.opt("skirt_height").set(3);
        test_slicing({TestMesh::cube_20x20x20}, config);
    }
}

TEST_CASE("Z moves", "[retraction]") {

    TestConfig config;
    config.printer.items.opt("start_gcode").set("");
    config.print.items.opt("retract_length").set(0.0);
    config.print.items.opt("retract_layer_change").set(false);
    config.print.items.opt("retract_lift").set(0.2);

    bool retracted = false;
    unsigned layer_changes_with_retraction = 0;
    unsigned retractions = 0;
    unsigned z_restores = 0;

    std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);

    if constexpr(debug_files) {
        std::ofstream file{"zmoves.gcode"};
        file << gcode;
    }

	GCodeReader parser;
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.retracting(self)) {
            retracted = true;
            retractions++;
        } else if (line.extruding(self) && retracted) {
            retracted = 0;
        }

        if (line.dist_Z(self) != 0 && retracted) {
            layer_changes_with_retraction++;
        }

        if (line.dist_Z(self) < 0) {
            z_restores++;
        }
    });

    INFO("no retraction on layer change");
    CHECK(layer_changes_with_retraction == 0);
    INFO("no retractions");
    CHECK(retractions == 0);
    INFO("no lift");
    CHECK(z_restores == 0);
}

TEST_CASE("Firmware retraction handling", "[retraction]") {

    TestConfig config;
    config.printer.items.opt("use_firmware_retraction").set(true);

    bool retracted = false;
    unsigned double_retractions = 0;
    unsigned double_unretractions = 0;

    std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
	GCodeReader parser;
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.cmd_is("G10")) {
            if (retracted)
                double_retractions++;
            retracted = true;
        } else if (line.cmd_is("G11")) {
            if (!retracted)
                double_unretractions++;
            retracted = 0;
        }
    });
    INFO("No double retractions");
    CHECK(double_retractions == 0);
    INFO("No double unretractions");
    CHECK(double_unretractions == 0);
}

TEST_CASE("Firmware retraction when length is 0", "[retraction]") {

    TestConfig config;
    config.printer.items.opt("use_firmware_retraction").set(true);
    config.print.items.opt("retract_length").set(0.0);

    bool retracted = false;

    std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
	GCodeReader parser;
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.cmd_is("G10")) {
            retracted = true;
        }
    });
    INFO("Retracting also when --retract-length is 0 but --use-firmware-retraction is enabled");
    CHECK(retracted);
}

std::vector<double> get_lift_layers(const TestConfig& config) {
    Print print;
    Domain::Model model;
    Test::init_print({TestMesh::cube_20x20x20}, print, model, config, 2);
    std::string gcode = Test::gcode(print);

    std::vector<double> result;
	GCodeReader parser;
    parser.parse_buffer(gcode, [&] (GCodeReader &self, const GCodeReader::GCodeLine &line) {
        if (line.cmd_is("G1") && line.dist_Z(self) < 0) {
            result.push_back(line.new_Z(self));
        }
    });
    return result;
}

bool values_are_in_range(const std::vector<double>& values, double from, double to) {
    for (const double& value : values) {
        if (value < from || value > to) {
            return false;
        }
    }
    return true;
}

TEST_CASE("Lift above/bellow layers", "[retraction]") {

    TestConfig config{4, 0.6};

    for (auto& tool : config.tool) {
        tool.overrides.set("retract_lift", 3.0);
        tool.overrides.set("retract_lift_above", 0.0);
        tool.overrides.set("retract_lift_below", 0.0);
    }
    config.tool.at(1).overrides.set("retract_lift", 4.0);
    config.tool.at(1).overrides.set("retract_lift_above", 0.0);
    config.tool.at(1).overrides.set("retract_lift_below", 0.0);

    config.printer.items.opt("start_gcode").set("" );

    std::vector<double> lift_layers = get_lift_layers(config);
    INFO("lift takes place when above/below == 0");
    CHECK(!lift_layers.empty());

    for (auto& tool : config.tool) {
        tool.overrides.set("retract_lift_above", 5.0);
        tool.overrides.set("retract_lift_below", 15.0);
    }

    config.tool.at(1).overrides.set("retract_lift_above", 6.0);
    config.tool.at(1).overrides.set("retract_lift_below", 13.0);

    lift_layers = get_lift_layers(config);
    INFO("lift takes place when above/below != 0");
    CHECK(!lift_layers.empty());

    double retract_lift_above = config.tool.at(0).overrides.get("retract_lift_above")->get<double>();
    double retract_lift_below = config.tool.at(0).overrides.get("retract_lift_below")->get<double>();

    INFO("Z is not lifted above/below the configured value");
    CHECK(values_are_in_range(lift_layers, retract_lift_above, retract_lift_below));

    // check lifting with different values for 2. extruder
    config.print.items.opt("perimeter_extruder").set(2);
    config.print.items.opt("infill_extruder").set(2);

    for (auto& tool : config.tool) {
        tool.overrides.set("retract_lift_above", 0.0);
        tool.overrides.set("retract_lift_below", 0.0);
    }

    config.tool.at(1).overrides.set("retract_lift_above", 0.0);
    config.tool.at(1).overrides.set("retract_lift_below", 0.0);

    lift_layers = get_lift_layers(config);
    INFO("lift takes place when above/below == 0  for 2. extruder");
    CHECK(!lift_layers.empty());

    for (auto& tool : config.tool) {
        tool.overrides.set("retract_lift_above", 5.0);
        tool.overrides.set("retract_lift_below", 15.0);
    }
    config.tool.at(1).overrides.set("retract_lift_above", 6.0);
    config.tool.at(1).overrides.set("retract_lift_below", 13.0);

    lift_layers = get_lift_layers(config);
    INFO("lift takes place when above/below != 0 for 2. extruder");
    CHECK(!lift_layers.empty());

    retract_lift_above = config.tool.at(1).overrides.get("retract_lift_above")->get<double>();
    retract_lift_below = config.tool.at(1).overrides.get("retract_lift_below")->get<double>();

    INFO("Z is not lifted above/below the configured value for 2. extruder");
    CHECK(values_are_in_range(lift_layers, retract_lift_above, retract_lift_below));
}

TEST_CASE("The extra length is de-retracted after a wipe", "[retraction]")
{
    TestConfig config;
    config.print.items.opt("wipe").set(true);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_before_travel").set(2.0);
    // The extra length may be negative.
    const double restart_extra = GENERATE(0.2, -0.1);
    config.print.items.opt("retract_restart_extra").set(restart_extra);
    const double retract_before_wipe = GENERATE(0., 50.);
    CAPTURE(restart_extra, retract_before_wipe);
    config.print.items.opt("retract_before_wipe").set(Percentage{retract_before_wipe});

    const std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);

    double retracted       = 0.;
    unsigned wipes         = 0;
    unsigned deretractions = 0;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.retracting(self)) {
                if (line.dist_XY(self) > 0) {
                    ++wipes;
                }
                retracted -= line.dist_E(self);
            } else if (line.extruding(self) && retracted > 0.) {
                INFO("The retracted length and the extra length are de-retracted");
                CHECK(line.dist_E(self) == Approx(retracted + restart_extra).margin(1e-5));
                ++deretractions;
                retracted = 0.;
            }
        }
    );
    CHECK(wipes > 0);
    CHECK(deretractions > 0);
}

TEST_CASE(
    "A layer change template which reports a retraction keeps the extra length of a wipe",
    "[retraction]"
)
{
    TestConfig config;
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.print.items.opt("wipe").set(true);
    config.print.items.opt("retract_layer_change").set(true);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_before_travel").set(2.0);
    config.print.items.opt("retract_before_wipe").set(Percentage{0.});
    // A negative extra length, which a template must not be blamed for.
    config.print.items.opt("retract_restart_extra").set(-0.1);
    // The template retracts 0.2 mm more and reports it.
    config.printer.items.opt("layer_gcode")
        .set(std::string{"G1 E-0.2 F1500\n{e_retracted[0] = e_retracted[0] + 0.2}"});

    const std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
    CHECK(gcode.find("Failed to process the custom G-code template") == std::string::npos);

    // The de-retraction after the template is the retracted length plus the negative extra.
    GCodeReader parser;
    parser.set_use_relative_e_distances(true);
    double retracted{0.};
    bool after_template{false};
    int deretractions{0};
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const double dE{line.dist_E(self)};
            const bool moves_xy{line.dist_XY(self) > 0.};
            if (dE < 0.) {
                retracted -= dE;
                // The retraction of the template, without a move.
                after_template = after_template || (!moves_xy && std::abs(dE + 0.2) < 1e-6);
            } else if (dE > 0. && !moves_xy) {
                if (after_template) {
                    CHECK(dE == Approx(retracted - 0.1).margin(1e-5));
                    ++deretractions;
                }
                retracted      = 0.;
                after_template = false;
            } else if (dE > 0.) {
                retracted = 0.;
                after_template = false;
            }
        }
    );
    CHECK(deretractions > 0);
}

TEST_CASE(
    "A retraction of the slicer after a template sets the configured extra length, with or without "
    "wipe",
    "[retraction]"
)
{
    // Extruder::retract() sets the configured extra length whenever the slicer retracts more after
    // a template reported a retraction and an extra length. A wipe which does the retraction sets
    // it the same way.
    const bool wipe = GENERATE(false, true);
    CAPTURE(wipe);
    TestConfig config;
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.print.items.opt("wipe").set(wipe);
    config.print.items.opt("retract_layer_change").set(true);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_before_travel").set(2.0);
    config.print.items.opt("retract_before_wipe").set(Percentage{0.});
    config.print.items.opt("retract_restart_extra").set(0.);
    // A template before the layer change retracts 0.2 mm and asks for 0.3 mm of extra length.
    config.printer.items.opt("before_layer_gcode")
        .set(
            std::string{
                "G1 E-0.2 F1500\n{e_retracted[0] = e_retracted[0] + 0.2}{e_restart_extra[0] = 0.3}"
            }
        );

    const std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
    CHECK(gcode.find("Failed to process the custom G-code template") == std::string::npos);

    // The de-retraction after the template is the retracted length plus the configured extra (0).
    GCodeReader parser;
    parser.set_use_relative_e_distances(true);
    double retracted{0.};
    bool after_template{false};
    int deretractions{0};
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const double dE{line.dist_E(self)};
            const bool moves_xy{line.dist_XY(self) > 0.};
            if (dE < 0.) {
                retracted -= dE;
                // The retraction of the template, without a move.
                after_template = after_template || (!moves_xy && std::abs(dE + 0.2) < 1e-6);
            } else if (dE > 0. && !moves_xy) {
                if (after_template) {
                    CHECK(dE == Approx(retracted).margin(1e-5));
                    ++deretractions;
                }
                retracted      = 0.;
                after_template = false;
            } else if (dE > 0.) {
                retracted      = 0.;
                after_template = false;
            }
        }
    );
    CHECK(deretractions > 0);
}

TEST_CASE("A template may report a negative extra length on restart", "[retraction]")
{
    // The extra length of a de-retraction may be negative, in the configuration as from a
    // template. It pushes back less than was retracted, but never retracts more.
    const double restart_extra = GENERATE(-0.1, -5.);
    CAPTURE(restart_extra);
    TestConfig config;
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.print.items.opt("retract_layer_change").set(true);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_before_travel").set(2.0);
    config.print.items.opt("retract_restart_extra").set(0.);
    // The template after the layer change retracts 0.2 mm more and asks for a negative extra.
    config.printer.items.opt("layer_gcode")
        .set(
            "G1 E-0.2 F1500\n{e_retracted[0] = e_retracted[0] + 0.2}{e_restart_extra[0] = "
            + std::to_string(restart_extra)
            + "}"
        );

    const std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
    CHECK(gcode.find("Failed to process the custom G-code template") == std::string::npos);

    GCodeReader parser;
    parser.set_use_relative_e_distances(true);
    double retracted{0.};
    bool after_template{false};
    int templates{0};
    int deretractions{0};
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            const double dE{line.dist_E(self)};
            const bool moves_xy{line.dist_XY(self) > 0.};
            if (dE < 0.) {
                INFO(
                    "No retraction follows the template before the next extrusion, line "
                    << line.raw()
                );
                CHECK(!after_template);
                retracted -= dE;
                // The retraction of the template, without a move.
                if (!moves_xy && std::abs(dE + 0.2) < 1e-6) {
                    after_template = true;
                    ++templates;
                }
            } else if (dE > 0. && !moves_xy) {
                if (after_template) {
                    CHECK(dE == Approx(retracted + restart_extra).margin(1e-5));
                    ++deretractions;
                }
                retracted      = 0.;
                after_template = false;
            } else if (dE > 0.) {
                retracted      = 0.;
                after_template = false;
            }
        }
    );
    CHECK(templates > 0);
    if (restart_extra > -1.2) {
        // The retracted length is 1.2 mm.
        CHECK(deretractions == templates);
    } else {
        // Nothing is pushed back, the next extrusion starts retracted.
        CHECK(deretractions == 0);
    }
}

TEST_CASE("A negative extra length longer than the retraction de-retracts nothing", "[retraction]")
{
    // The de-retraction pushes back the retracted length plus the extra, but never less than
    // nothing: it does not retract further.
    const bool firmware = GENERATE(false, true);
    CAPTURE(firmware);
    TestConfig config;
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.printer.items.opt("use_firmware_retraction").set(firmware);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_length").set(1.0);
    config.print.items.opt("retract_before_travel").set(2.0);
    config.print.items.opt("retract_restart_extra").set(-1.5);

    const std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);

    GCodeReader parser;
    parser.set_use_relative_e_distances(true);
    int retractions{0};
    int deretractions{0};
    bool retracted{false};
    bool firmware_retracted{false};
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.cmd_is("G10")) {
                ++retractions;
                firmware_retracted = true;
            } else if (line.cmd_is("G11")) {
                ++deretractions;
                firmware_retracted = false;
            } else if (line.cmd_is("G1") && line.dist_XY(self) == 0.) {
                const double dE{line.dist_E(self)};
                if (dE < 0.) {
                    INFO("A retraction while retracted, line " << line.raw());
                    CHECK(!retracted);
                    ++retractions;
                    retracted = true;
                } else if (dE > 0.) {
                    ++deretractions;
                }
            } else if (line.extruding(self) && line.dist_XY(self) > 0.) {
                // Firmware retraction de-retracts by its own length, so every extrusion after
                // a G10 must follow a G11.
                INFO("An extrusion while retracted by the firmware, line " << line.raw());
                CHECK(!firmware_retracted);
                retracted = false;
            }
        }
    );
    CHECK(retractions > 0);
    if (firmware) {
        CHECK(deretractions > 0);
    } else {
        // Nothing is pushed back after a retraction of 1 mm with an extra length of -1.5 mm.
        CHECK(deretractions == 0);
    }
}

TEST_CASE(
    "Firmware de-retraction keeps absolute E in sync with a negative extra length on restart",
    "[retraction]"
)
{
    // The firmware keeps its E position over G10 and G11, and so must the slicer. The filament start G-code primes
    // to E1 and the extra length cancels the de-retraction: the first extrusion must still continue from E1, or from
    // E0 after a reset.
    TestConfig config;
    config.printer.items.opt("use_relative_e_distances").set(false);
    config.printer.items.opt("use_firmware_retraction").set(true);
    config.print.items.opt("only_retract_when_crossing_perimeters").set(false);
    config.print.items.opt("retract_before_travel").set(2.0);
    config.print.items.opt("retract_restart_extra").set(-1.5);
    config.print.items.opt("wipe").set(false);
    for (auto& filament_settings : config.filament) {
        filament_settings.items.opt("start_filament_gcode")
            .set(std::string{"G92 E0\nG1 E1 F300\n{e_position[0] = 1}\n"});
    }

    const std::string gcode = Slic3r::Test::slice({TestMesh::cube_20x20x20}, config);
    CHECK(gcode.find("G11") != std::string::npos);

    GCodeReader parser;
    // The E position of the firmware, which G10 and G11 do not change.
    double e{0.};
    int extrusions{0};
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.cmd_is("G92")) {
                if (line.has_e()) {
                    e = line.e();
                }
            } else if ((line.cmd_is("G1") || line.cmd_is("G2") || line.cmd_is("G3"))
                       && line.has_e()) {
                if (line.dist_XY(self) > 0.) {
                    INFO("An extruding move from E" << e << ", line " << line.raw());
                    CHECK(line.e() > e);
                    ++extrusions;
                }
                e = line.e();
            }
        }
    );
    CHECK(extrusions > 0);
}
