#include <catch2/catch_test_macros.hpp>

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

    PressureAdvanceTrace trace;
    std::map<int, double> state;
    int active_tool{0};
    bool in_wipe_tower{false};
    bool wipe_tower_type{false};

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
        } else if (std::regex_match(line, match, tool_re)) {
            active_tool = std::stoi(match[1]);
        } else if (std::regex_match(line, match, m572_drive_re)) {
            const int drive{std::stoi(match[1])};
            const double value{std::stod(match[2])};
            trace.commands.push_back({line, active_tool, drive, value});
            state[drive] = value;
        } else if (std::regex_match(line, match, klipper_re)
                   || std::regex_match(line, match, m572_re)
                   || std::regex_match(line, match, m900_re))
        {
            const double value{std::stod(match[1])};
            trace.commands.push_back({line, active_tool, std::nullopt, value});
            state[shared_drive ? 0 : active_tool] = value;
        } else if (!in_wipe_tower
                   && !wipe_tower_type
                   && std::regex_match(line, match, extrusion_re)
                   && std::stod(match[1]) > 0.)
        {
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
        {GCodeFlavor::gcfRepRapFirmware, "", std::regex{R"(^M572 D0 S.*)"}},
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
