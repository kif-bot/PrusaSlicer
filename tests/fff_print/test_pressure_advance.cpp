#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "test_data.hpp"

using namespace Slic3r;
using Domain::GCodeFlavor;
using Domain::PressureAdvance;
using Test::TestConfig;
using Test::TestMesh;

namespace {

// Pressure advance values of the two filaments, distinct so that a value set for the wrong tool
// shows up.
const std::vector<double> pressure_advance_values{0.05, 0.07};

TestConfig two_tool_wipe_tower_config(
    const GCodeFlavor flavor,
    const PressureAdvance pressure_advance,
    const std::string& vendor_id = {}
)
{
    TestConfig config{2};
    config.hw_config.vendor_id = vendor_id;
    config.printer.items.opt("gcode_flavor").set(flavor);
    // The wipe tower requires relative extrusions with a reset at each layer.
    config.printer.items.opt("use_relative_e_distances").set(true);
    config.printer.items.opt("layer_gcode").set(std::string{"G92 E0"});
    config.printer.items.opt("toolchange_gcode").set(std::string{"T[next_extruder]"});
    config.printer.items.opt("machine_limits_usage")
        .set(Domain::MachineLimitsUsage::TimeEstimateOnly);
    config.print.items.opt("wipe_tower").set(true);
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("perimeter_extruder").set(1);
    config.print.items.opt("infill_extruder").set(2);
    config.print.items.opt("solid_infill_extruder").set(2);
    config.print.items.opt("support_material_extruder").set(0);
    config.print.items.opt("support_material_interface_extruder").set(0);
    for (size_t i = 0; i < 2; ++i) {
        config.filament[i].items.opt("filament_multitool_ramming").set(true);
        config.filament[i].items.opt("pressure_advance").set(pressure_advance);
        config.filament[i].items.opt("pressure_advance_value").set(pressure_advance_values[i]);
    }
    return config;
}

struct PressureAdvanceLine
{
    std::string line;
    int active_tool;
    // The extruder drive the command names, if it names one (RepRapFirmware M572 D).
    std::optional<int> drive;
    double value;
    // Emitted at a tool select, before the tool extrudes; otherwise by the wipe tower, which
    // switches pressure advance off for the ramming after the tool extruded.
    bool at_tool_select;
    // In the unload of the active tool by the wipe tower, before the next tool is selected.
    bool in_unload;
};

struct PressureAdvanceTrace
{
    std::vector<PressureAdvanceLine> commands;
    // Pressure advance value in effect for the active tool at each extrusion of the object (not of
    // the wipe tower), with the tool. Empty optional if no value was set for that tool yet.
    std::vector<std::pair<int, std::optional<double>>> object_extrusions;
};

// Reads the pressure advance commands of any flavour from the G-code. A command without a drive
// applies to the drive of the active tool, which is drive 0 for all tools when they share it.
PressureAdvanceTrace
trace_pressure_advance(const std::string& gcode, const bool shared_drive = false)
{
    static const std::regex tool_re{R"(^T(\d+)\b.*)"};
    static const std::regex klipper_re{R"(^SET_PRESSURE_ADVANCE ADVANCE=([0-9.]+)\s*$)"};
    static const std::regex m572_drive_re{R"(^M572 D(\d+) S([0-9.]+)\s*$)"};
    static const std::regex m572_re{R"(^M572 S([0-9.]+)\s*$)"};
    static const std::regex m900_re{R"(^M900 K([0-9.]+)\s*$)"};
    static const std::regex extrusion_re{R"(^G1 .*E([0-9.]+).*)"};
    // Any pressure advance command, of any flavour.
    static const std::regex any_command_re{R"(^(SET_PRESSURE_ADVANCE|M572|M900)\b.*)"};

    PressureAdvanceTrace trace;
    std::map<int, double> state;
    int active_tool{0};
    bool in_wipe_tower{false};
    bool wipe_tower_type{false};
    bool extruded_since_tool_select{false};
    bool in_unload{false};

    std::istringstream stream{gcode};
    std::string line;
    std::smatch match;
    while (std::getline(stream, line)) {
        if (line.rfind(";TYPE:", 0) == 0) {
            // Priming lines and the wipe tower body are not inside the tool change markers.
            wipe_tower_type = line == ";TYPE:Wipe tower";
        } else if (line.rfind("; CP TOOLCHANGE START", 0) == 0) {
            in_wipe_tower = true;
        } else if (line.rfind("; CP TOOLCHANGE END", 0) == 0) {
            in_wipe_tower = false;
        } else if (line.rfind("; CP TOOLCHANGE UNLOAD", 0) == 0) {
            in_unload = true;
        } else if (std::regex_match(line, match, tool_re)) {
            active_tool = std::stoi(match[1]);
            extruded_since_tool_select = false;
            in_unload = false;
        } else if (std::regex_match(line, match, m572_drive_re)) {
            const int drive{std::stoi(match[1])};
            const double value{std::stod(match[2])};
            trace.commands.push_back(
                {line, active_tool, drive, value, !extruded_since_tool_select, in_unload}
            );
            state[drive] = value;
        } else if (std::regex_match(line, match, klipper_re)
                   || std::regex_match(line, match, m572_re)
                   || std::regex_match(line, match, m900_re))
        {
            const double value{std::stod(match[1])};
            trace.commands.push_back(
                {line, active_tool, std::nullopt, value, !extruded_since_tool_select, in_unload}
            );
            state[shared_drive ? 0 : active_tool] = value;
        } else if (std::regex_match(line, any_command_re)) {
            // A pressure advance command of a form this trace does not know.
            FAIL_CHECK("Unknown pressure advance command: " << line);
        } else if (std::regex_match(line, match, extrusion_re) && std::stod(match[1]) > 0.) {
            extruded_since_tool_select = true;
            if (in_wipe_tower || wipe_tower_type) {
                continue;
            }
            const auto it{state.find(shared_drive ? 0 : active_tool)};
            trace.object_extrusions.emplace_back(
                active_tool,
                it == state.end() ? std::nullopt : std::optional<double>{it->second}
            );
        }
    }
    return trace;
}

std::string slice_cube(const TestConfig& config)
{
    return Test::slice({TestMesh::cube_20x20x20}, config);
}

} // namespace

TEST_CASE(
    "The wipe tower switches pressure advance off with the command that sets it",
    "[PressureAdvance][WipeTower]"
)
{
    struct Case
    {
        GCodeFlavor flavor;
        std::string vendor_id;
        std::regex command;
    };

    const std::vector<Case> cases{
        {GCodeFlavor::gcfKlipper, "", std::regex{R"(^SET_PRESSURE_ADVANCE ADVANCE=.*)"}},
        {GCodeFlavor::gcfMarlinFirmware, "", std::regex{R"(^M900 K.*)"}},
        {GCodeFlavor::gcfMarlinFirmware, "PrusaResearch", std::regex{R"(^M572 S.*)"}},
        {GCodeFlavor::gcfMarlinLegacy, "", std::regex{R"(^M900 K.*)"}},
        {GCodeFlavor::gcfPrusaFirmwareBuddy, "", std::regex{R"(^M572 S.*)"}},
        {GCodeFlavor::gcfRepRapFirmware, "", std::regex{R"(^M572 D\d+ S.*)"}},
    };

    for (const Case& c : cases) {
        CAPTURE(static_cast<int>(c.flavor), c.vendor_id);
        const std::string gcode{
            slice_cube(two_tool_wipe_tower_config(c.flavor, PressureAdvance::Enabled, c.vendor_id))
        };
        // The slicer sets the pressure advance of every RepRapFirmware tool on drive 0.
        const PressureAdvanceTrace trace{
            trace_pressure_advance(gcode, c.flavor == GCodeFlavor::gcfRepRapFirmware)
        };

        // The wipe tower switched pressure advance off at least once, and set it again.
        const auto zero_count = std::count_if(
            trace.commands.begin(),
            trace.commands.end(),
            [](const PressureAdvanceLine& l) { return l.value == 0.; }
        );
        CHECK(zero_count > 0);

        for (const PressureAdvanceLine& command : trace.commands) {
            CAPTURE(command.line, command.active_tool);
            // Every command, the one switching pressure advance off included, has the form the
            // slicer uses to set it for this firmware.
            CHECK(std::regex_match(command.line, c.command));
            // RepRapFirmware: the tool select sets drive 0, the wipe tower switches off only the
            // drive of the unloaded tool.
            if (command.drive) {
                CHECK(*command.drive == (command.at_tool_select ? 0 : command.active_tool));
            }
        }

        // Every object extrusion runs with the pressure advance of its own filament.
        REQUIRE(!trace.object_extrusions.empty());
        for (const auto& [tool, value] : trace.object_extrusions) {
            CAPTURE(tool);
            REQUIRE(value.has_value());
            CHECK(*value == pressure_advance_values.at(tool));
        }
    }
}

TEST_CASE(
    "The wipe tower emits no pressure advance command for a firmware without one",
    "[PressureAdvance][WipeTower]"
)
{
    for (const GCodeFlavor flavor : {GCodeFlavor::gcfRepetier, GCodeFlavor::gcfRepRapSprinter}) {
        CAPTURE(static_cast<int>(flavor));
        for (const PressureAdvance mode : {PressureAdvance::Enabled, PressureAdvance::Disabled}) {
            CAPTURE(static_cast<int>(mode));
            const std::string gcode{slice_cube(two_tool_wipe_tower_config(flavor, mode))};
            CHECK(trace_pressure_advance(gcode).commands.empty());
        }
    }
}

TEST_CASE(
    "Pressure advance of a single extruder multi-material printer is set on its only drive",
    "[PressureAdvance][WipeTower]"
)
{
    TestConfig config{
        two_tool_wipe_tower_config(GCodeFlavor::gcfRepRapFirmware, PressureAdvance::Enabled)
    };
    config.printer.items.opt("single_extruder_multi_material").set(true);

    const PressureAdvanceTrace trace{trace_pressure_advance(slice_cube(config), true)};

    REQUIRE(!trace.commands.empty());
    for (const PressureAdvanceLine& command : trace.commands) {
        CAPTURE(command.line, command.active_tool);
        REQUIRE(command.drive.has_value());
        CHECK(*command.drive == 0);
    }

    REQUIRE(!trace.object_extrusions.empty());
    for (const auto& [tool, value] : trace.object_extrusions) {
        CAPTURE(tool);
        REQUIRE(value.has_value());
        CHECK(*value == pressure_advance_values.at(tool));
    }
}

namespace {

struct FlavorCase
{
    GCodeFlavor flavor;
    std::string vendor_id;
};

const std::vector<FlavorCase> flavors_with_pressure_advance{
    {GCodeFlavor::gcfKlipper, ""},
    {GCodeFlavor::gcfMarlinFirmware, ""},
    {GCodeFlavor::gcfMarlinFirmware, "PrusaResearch"},
    {GCodeFlavor::gcfMarlinLegacy, ""},
    {GCodeFlavor::gcfPrusaFirmwareBuddy, ""},
    {GCodeFlavor::gcfRepRapFirmware, ""},
};

// The slicer sets the pressure advance of every RepRapFirmware tool on drive 0.
PressureAdvanceTrace trace_pressure_advance(const std::string& gcode, const FlavorCase& c)
{
    return trace_pressure_advance(gcode, c.flavor == GCodeFlavor::gcfRepRapFirmware);
}

} // namespace

TEST_CASE(
    "The wipe tower leaves a pressure advance which the slicer does not manage alone",
    "[PressureAdvance][WipeTower]"
)
{
    for (const FlavorCase& c : flavors_with_pressure_advance) {
        CAPTURE(static_cast<int>(c.flavor), c.vendor_id);

        // Pressure advance disabled for both filaments, e.g. set in the firmware configuration:
        // no command at all.
        const std::string disabled{
            slice_cube(two_tool_wipe_tower_config(c.flavor, PressureAdvance::Disabled, c.vendor_id))
        };
        CHECK(trace_pressure_advance(disabled, c).commands.empty());

        // Disabled only for the first filament: no command while the first tool is active, the
        // second one gets its value and is switched off for its ramming.
        TestConfig config{
            two_tool_wipe_tower_config(c.flavor, PressureAdvance::Enabled, c.vendor_id)
        };
        config.filament[0].items.opt("pressure_advance").set(PressureAdvance::Disabled);
        const PressureAdvanceTrace mixed{trace_pressure_advance(slice_cube(config), c)};
        REQUIRE(!mixed.commands.empty());
        for (const PressureAdvanceLine& command : mixed.commands) {
            CAPTURE(command.line);
            CHECK(command.active_tool == 1);
        }
        for (const auto& [tool, value] : mixed.object_extrusions) {
            CAPTURE(tool);
            if (tool == 1) {
                REQUIRE(value.has_value());
                CHECK(*value == pressure_advance_values.at(1));
            }
        }
    }
}

TEST_CASE(
    "The wipe tower switches off only the RepRapFirmware drive of the unloaded tool",
    "[PressureAdvance][WipeTower]"
)
{
    // Two tools with their own drives (M563 P0 D0, M563 P1 D1). The pressure advance of the first
    // filament is set in the firmware configuration on drive 0.
    TestConfig config{
        two_tool_wipe_tower_config(GCodeFlavor::gcfRepRapFirmware, PressureAdvance::Enabled)
    };
    config.filament[0].items.opt("pressure_advance").set(PressureAdvance::Disabled);
    const PressureAdvanceTrace trace{trace_pressure_advance(slice_cube(config))};

    REQUIRE(!trace.commands.empty());
    for (const PressureAdvanceLine& command : trace.commands) {
        CAPTURE(command.line, command.active_tool, command.at_tool_select);
        REQUIRE(command.drive.has_value());
        // Drive 0 keeps the value of the firmware configuration: nothing switches it off.
        CHECK(!(*command.drive == 0 && command.value == 0.));
        // The unload of the second tool switches off its own drive only.
        if (!command.at_tool_select) {
            CHECK(*command.drive == 1);
        }
    }
    // The second tool is unloaded with its drive switched off, before the first tool is selected.
    CHECK(
        std::any_of(
            trace.commands.begin(),
            trace.commands.end(),
            [](const PressureAdvanceLine& l)
            { return l.in_unload && l.active_tool == 1 && l.line == "M572 D1 S0"; }
        )
    );
}

TEST_CASE(
    "A RepRapFirmware tool with a drive of its own sets no pressure advance of zero on drive 0",
    "[PressureAdvance]"
)
{
    // Two tools with their own drives, without ramming, so that the wipe tower emits nothing. The
    // first filament's pressure advance is set in the firmware configuration on drive 0, the
    // second one's is enabled with a value of zero.
    TestConfig config{
        two_tool_wipe_tower_config(GCodeFlavor::gcfRepRapFirmware, PressureAdvance::Enabled)
    };
    config.filament[0].items.opt("pressure_advance").set(PressureAdvance::Disabled);
    for (size_t i = 0; i < 2; ++i) {
        config.filament[i].items.opt("filament_multitool_ramming").set(false);
    }
    config.filament[1].items.opt("pressure_advance_value").set(0.);
    const std::string gcode{slice_cube(config)};

    // The print goes from the first tool to the second and back.
    std::istringstream stream{gcode};
    std::string line;
    std::vector<int> tools;
    while (std::getline(stream, line)) {
        if (line.size() >= 2 && line[0] == 'T' && std::isdigit(static_cast<unsigned char>(line[1]))) {
            tools.push_back(line[1] - '0');
        }
    }
    const auto first_tool_0 = std::find(tools.begin(), tools.end(), 0);
    const auto then_tool_1  = std::find(first_tool_0, tools.end(), 1);
    REQUIRE(then_tool_1 != tools.end());
    REQUIRE(std::find(then_tool_1, tools.end(), 0) != tools.end());

    // The slicer names drive 0 for every tool, so it sets no zero there.
    CHECK(trace_pressure_advance(gcode).commands.empty());
}

TEST_CASE(
    "A RepRapFirmware job with the first tool only sets no zero on a printer with several tools",
    "[PressureAdvance]"
)
{
    // The first tool may have a drive other than 0 (M563 P0 D1): the printer counts, not the job.
    TestConfig config{
        two_tool_wipe_tower_config(GCodeFlavor::gcfRepRapFirmware, PressureAdvance::Enabled)
    };
    config.print.items.opt("wipe_tower").set(false);
    config.print.items.opt("infill_extruder").set(1);
    config.print.items.opt("solid_infill_extruder").set(1);
    config.filament[0].items.opt("pressure_advance_value").set(0.);
    const std::string gcode{slice_cube(config)};
    REQUIRE(gcode.find("\nT1") == std::string::npos);
    CHECK(trace_pressure_advance(gcode).commands.empty());

    // A printer with one tool sets the zero on its drive 0.
    TestConfig single{1};
    single.printer.items.opt("gcode_flavor").set(GCodeFlavor::gcfRepRapFirmware);
    single.filament[0].items.opt("pressure_advance").set(PressureAdvance::Enabled);
    single.filament[0].items.opt("pressure_advance_value").set(0.);
    const PressureAdvanceTrace trace{trace_pressure_advance(slice_cube(single))};
    REQUIRE(trace.commands.size() == 1);
    CHECK(trace.commands.front().line == "M572 D0 S0");
}

TEST_CASE("An enabled pressure advance of zero is set explicitly", "[PressureAdvance][WipeTower]")
{
    for (const FlavorCase& c : flavors_with_pressure_advance) {
        CAPTURE(static_cast<int>(c.flavor), c.vendor_id);
        TestConfig config{
            two_tool_wipe_tower_config(c.flavor, PressureAdvance::Enabled, c.vendor_id)
        };
        config.filament[0].items.opt("pressure_advance_value").set(0.);
        // RepRapFirmware sets a zero only on drive 0 of a single extruder multi-material printer,
        // see the test above.
        if (c.flavor == GCodeFlavor::gcfRepRapFirmware) {
            config.printer.items.opt("single_extruder_multi_material").set(true);
        }
        const PressureAdvanceTrace trace{trace_pressure_advance(slice_cube(config), c)};

        // The tool select sets the zero, not only the wipe tower.
        CHECK(
            std::any_of(
                trace.commands.begin(),
                trace.commands.end(),
                [](const PressureAdvanceLine& l)
                { return l.at_tool_select && l.active_tool == 0 && l.value == 0.; }
            )
        );

        // Every object extrusion runs with the pressure advance of its filament, zero included,
        // from the first layer on.
        REQUIRE(!trace.object_extrusions.empty());
        for (const auto& [tool, value] : trace.object_extrusions) {
            CAPTURE(tool);
            REQUIRE(value.has_value());
            CHECK(*value == (tool == 0 ? 0. : pressure_advance_values.at(1)));
        }
    }
}

TEST_CASE(
    "Automatic pressure advance calibration follows the value set at a tool select",
    "[PressureAdvance][WipeTower]"
)
{
    const std::string gcode{slice_cube(two_tool_wipe_tower_config(
        GCodeFlavor::gcfPrusaFirmwareBuddy,
        PressureAdvance::AutomaticCalibration
    ))};
    const PressureAdvanceTrace trace{trace_pressure_advance(gcode)};

    // The wipe tower switches the managed pressure advance off for ramming, the tool select sets
    // it again.
    CHECK(
        std::any_of(
            trace.commands.begin(),
            trace.commands.end(),
            [](const PressureAdvanceLine& l) { return !l.at_tool_select && l.value == 0.; }
        )
    );
    REQUIRE(!trace.object_extrusions.empty());
    for (const auto& [tool, value] : trace.object_extrusions) {
        CAPTURE(tool);
        REQUIRE(value.has_value());
        CHECK(*value == pressure_advance_values.at(tool));
    }

    // Every value set by the tool select is followed by the calibration command.
    std::istringstream stream{gcode};
    std::string line;
    std::string previous;
    int calibrations{0};
    while (std::getline(stream, line)) {
        if (line == "M573 R") {
            ++calibrations;
            CHECK(std::regex_match(previous, std::regex{R"(^M572 S0\.0[57]\s*$)"}));
        }
        previous = line;
    }
    const auto tool_selects = std::count_if(
        trace.commands.begin(),
        trace.commands.end(),
        [](const PressureAdvanceLine& l) { return l.at_tool_select; }
    );
    CHECK(calibrations == tool_selects);
}

TEST_CASE(
    "A changed pressure advance mode or vendor reaches the wipe tower when the print is sliced again",
    "[PressureAdvance][WipeTower]"
)
{
    TestConfig config{
        two_tool_wipe_tower_config(GCodeFlavor::gcfMarlinFirmware, PressureAdvance::Enabled)
    };
    Print print;
    Domain::Model model;
    Test::init_print({TestMesh::cube_20x20x20}, print, model, config);
    const PressureAdvanceTrace enabled{trace_pressure_advance(Test::gcode(print))};
    REQUIRE(
        std::any_of(
            enabled.commands.begin(),
            enabled.commands.end(),
            [](const PressureAdvanceLine& l) { return !l.at_tool_select && l.line == "M900 K0"; }
        )
    );

    SECTION("The pressure advance of a filament becomes disabled")
    {
        config.filament[0].items.opt("pressure_advance").set(PressureAdvance::Disabled);
        Test::update_print(print, model, config);
        const PressureAdvanceTrace trace{trace_pressure_advance(Test::gcode(print))};
        REQUIRE(!trace.commands.empty());
        for (const PressureAdvanceLine& command : trace.commands) {
            CAPTURE(command.line, command.at_tool_select);
            CHECK(command.active_tool == 1);
        }
    }

    SECTION("The printer vendor changes the command")
    {
        config.hw_config.vendor_id = "PrusaResearch";
        Test::update_print(print, model, config);
        const PressureAdvanceTrace trace{trace_pressure_advance(Test::gcode(print))};
        REQUIRE(!trace.commands.empty());
        for (const PressureAdvanceLine& command : trace.commands) {
            CAPTURE(command.line, command.at_tool_select);
            CHECK(std::regex_match(command.line, std::regex{R"(^M572 S.*)"}));
        }
    }
}
