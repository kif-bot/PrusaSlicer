#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Domain/ConfigDef.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>
#include <nlohmann/json.hpp>

// --load of configurations written by PrusaSlicer 2.x (Export Config). The fixtures in test/data:
// legacy_2_9_7_mk4s_full.ini was saved by PrusaSlicer 2.9.7 with the system presets of the
// Original Prusa MK4S. legacy_2_9_7_mk4s_e2e.ini is the same configuration with non-default values
// of the common options. legacy_2_9_7_mk4s_e2e.expected is the configuration block of the G-code
// that PrusaSlicer 2.9.7 exported from legacy_2_9_7_mk4s_e2e.ini for a 20 mm cube.

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

fs::path data_path(const std::string& name)
{
    return fs::path(CLI_TEST_DATA_DIR) / name;
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

/**
 * @brief Collects what is written to the error output while it lives.
 */
class ErrorOutput
{
public:
    ErrorOutput() : m_previous(boost::nowide::cerr.rdbuf(m_output.rdbuf())) {}

    ~ErrorOutput()
    {
        boost::nowide::cerr.rdbuf(m_previous);
    }

    ErrorOutput(const ErrorOutput&)            = delete;
    ErrorOutput& operator=(const ErrorOutput&) = delete;

    std::string text() const
    {
        return m_output.str();
    }

private:
    std::ostringstream m_output;
    std::streambuf* m_previous;
};

/**
 * @brief The key / value pairs of the configuration block of an ASCII G-code file, or of a file
 * with one "key = value" pair on a line.
 */
std::map<std::string, std::string> read_config_block(const fs::path& path)
{
    boost::nowide::ifstream file(path.string());
    REQUIRE(bool(file));
    std::map<std::string, std::string> values;
    bool in_block{false};
    bool gcode{false};
    for (std::string line; std::getline(file, line);) {
        if (line == "; prusaslicer_config = begin") {
            gcode    = true;
            in_block = true;
            continue;
        }
        if (line == "; prusaslicer_config = end") {
            in_block = false;
            continue;
        }
        if (gcode && (!in_block || !line.starts_with("; ")))
            continue;
        const std::string entry{gcode ? line.substr(2) : line};
        const std::size_t separator{entry.find(" = ")};
        if (separator == std::string::npos)
            continue;
        values[entry.substr(0, separator)] = entry.substr(separator + 3);
    }
    return values;
}

App::InitParams make_legacy_params(
    const std::vector<fs::path>& config_paths,
    const fs::path& model_path,
    const fs::path& gcode_path
)
{
    App::InitParams params;
    for (const fs::path& config_path : config_paths)
        params.input.config_files.push_back(config_path.string());
    params.input.input_files.push_back(model_path.string());
    params.action.export_gcode = true;
    params.misc.output         = gcode_path.string();
    return params;
}

int run_cli(App::InitParams params)
{
    return App::CLI::run(params);
}

// Options whose value in the G-code of PrusaSlicer 3.0 differs from PrusaSlicer 2.9.7 for the same
// configuration, and why.
const std::map<std::string, std::string>& expected_differences()
{
    static const std::map<std::string, std::string> differences{
        // Decided for the import (#8): a maximum detour in percent is not supported.
        {"avoid_crossing_perimeters_max_detour", "a percent value is imported as 0 (no limit)"},
        // Decided for the import (#8): the load and unload time are one filament change time.
        {"filament_load_time", "replaced by filament_change_time"},
        {"filament_unload_time", "replaced by filament_change_time"},
        // The same meaning, written differently by PrusaSlicer 3.0.
        {"support_material", "support_material + support_material_auto are one support mode"},
        {"first_layer_infill_speed", "the 2.x first layer infill speed is the solid infill speed"},
        {"first_layer_extrusion_width", "a width in percent of the first layer height is written in mm"},
        {"extruder_colour", "an empty extruder colour is written as the filament colour"},
        // The names of the presets of PrusaSlicer 2.x are not part of the configuration.
        {"default_filament_profile", "not imported"},
        {"default_print_profile", "not imported"},
    };
    return differences;
}

} // namespace

TEST_CASE("CLI slices with a PrusaSlicer 2.x configuration as PrusaSlicer 2.9.7", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";

    const ErrorOutput errors;
    const int result =
        run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_e2e.ini")}, cube_stl_path, gcode_path));
    INFO(errors.text());
    REQUIRE(result == EXIT_SUCCESS);
    REQUIRE(fs::is_regular_file(gcode_path));

    // The values that are not imported as they were are listed.
    CHECK(errors.text().find("imported with these differences") != std::string::npos);
    CHECK(errors.text().find("approximated: avoid_crossing_perimeters_max_detour = 20%") != std::string::npos);
    CHECK(errors.text().find("filament_change_time = 10.5") != std::string::npos);

    const std::map<std::string, std::string> expected{read_config_block(data_path("legacy_2_9_7_mk4s_e2e.expected"))};
    const std::map<std::string, std::string> actual{read_config_block(gcode_path)};
    REQUIRE(!expected.empty());
    REQUIRE(!actual.empty());

    // Every option the G-code of both versions has gets the value of PrusaSlicer 2.9.7.
    std::set<std::string> compared;
    std::string differences;
    for (const auto& [key, value] : actual) {
        const auto expected_value = expected.find(key);
        if (expected_value == expected.end() || expected_differences().count(key) > 0)
            continue;
        if (value != expected_value->second)
            differences += key + ": " + expected_value->second + " -> " + value + "\n";
        compared.insert(key);
    }
    INFO(differences);
    CHECK(differences.empty());
    // The non-default values of legacy_2_9_7_mk4s_e2e.ini are among them.
    for (const std::string key :
         {"avoid_crossing_perimeters", "bed_temperature", "bottom_solid_layers", "brim_width",
          "external_perimeter_speed", "extrusion_multiplier", "fill_density", "fill_pattern",
          "first_layer_bed_temperature", "first_layer_height", "first_layer_temperature", "infill_speed",
          "layer_height", "max_fan_speed", "max_layer_height", "min_fan_speed", "min_layer_height",
          "perimeter_speed", "perimeters", "retract_length", "retract_speed", "seam_position", "skirts",
          "top_solid_layers", "travel_speed", "wipe", "z_offset"}) {
        INFO(key);
        CHECK(compared.count(key) > 0);
    }
    CHECK(actual.at("filament_change_time") == "10.5");
}

TEST_CASE("CLI loads several PrusaSlicer 2.x configurations as one", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path print_path    = temp_dir.path() / "print.ini";
    write_file(print_path, "binary_gcode = 0\nlayer_height = 0.1\nperimeters = 5\n");

    const ErrorOutput errors;
    const int result = run_cli(
        make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), print_path}, cube_stl_path, gcode_path)
    );
    INFO(errors.text());
    REQUIRE(result == EXIT_SUCCESS);
    // The system presets of PrusaSlicer 2.9.7 are imported as they are.
    CHECK(errors.text().find("imported with these differences") == std::string::npos);

    const std::map<std::string, std::string> actual{read_config_block(gcode_path)};
    // The values of the later file replace the earlier ones.
    CHECK(actual.at("layer_height") == "0.1");
    CHECK(actual.at("perimeters") == "5");
    CHECK(actual.at("retract_length") == "0.7");
}

TEST_CASE("CLI saves the vase mode of a PrusaSlicer 2.x configuration as the vase mode layer", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path vase_path     = temp_dir.path() / "vase.ini";
    write_file(vase_path, "binary_gcode = 0\nspiral_vase = 1\n");
    const std::vector<fs::path> config_paths{data_path("legacy_2_9_7_mk4s_full.ini"), vase_path};

    const fs::path gcode_path = temp_dir.path() / "vase.gcode";
    REQUIRE(run_cli(make_legacy_params(config_paths, cube_stl_path, gcode_path)) == EXIT_SUCCESS);

    // The import moves spiral vase to the vase mode layer of the project, as the desktop vase mode
    // has it, and --save writes it so.
    const fs::path saved_path = temp_dir.path() / "saved.json";
    App::InitParams save_params;
    for (const fs::path& config_path : config_paths)
        save_params.input.config_files.push_back(config_path.string());
    save_params.action.configuration_save = true;
    save_params.misc.output               = saved_path.string();
    REQUIRE(run_cli(save_params) == EXIT_SUCCESS);
    nlohmann::ordered_json saved;
    {
        boost::nowide::ifstream file(saved_path.string());
        saved = nlohmann::ordered_json::parse(file);
    }
    const nlohmann::ordered_json& configuration{
        saved.at(std::string{Biz::Format::ProjectFileConstants::CONFIGURATION})
    };
    CHECK(configuration.at(Domain::get_location_name(Domain::FDMConfigLocation::Print)).at("spiral_vase") == false);
    CHECK(configuration.at(Domain::get_location_name(Domain::FDMConfigLocation::MacroOverrides))
              .contains(Domain::vase_mode_layer_id()));

    // The saved configuration slices the same toolpaths.
    const fs::path saved_gcode_path = temp_dir.path() / "vase-saved.gcode";
    REQUIRE(run_cli(make_legacy_params({saved_path}, cube_stl_path, saved_gcode_path)) == EXIT_SUCCESS);
    CHECK(read_gcode_commands(saved_gcode_path) == read_gcode_commands(gcode_path));
}

TEST_CASE("CLI refuses a JSON configuration with another configuration", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path json_path     = temp_dir.path() / "config.json";
    write_file(json_path, "{}");

    const ErrorOutput errors;
    CHECK(
        run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), json_path}, cube_stl_path, gcode_path))
        == EXIT_FAILURE
    );
    CHECK(errors.text().find("A JSON configuration cannot be combined") != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE("CLI refuses a PrusaSlicer 2.x configuration of an unknown printer", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // A printer of another vendor (#658).
    write_file(
        printer_path,
        "printer_settings_id = My Ender\nprinter_model = NO_SUCH_PRINTER\n"
        "printer_notes = PRINTER_VENDOR_CREALITY\\nPRINTER_MODEL_NO_SUCH_PRINTER\\n\n"
    );

    const ErrorOutput errors;
    CHECK(
        run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), printer_path}, cube_stl_path, gcode_path))
        == EXIT_FAILURE
    );
    INFO(errors.text());
    CHECK(
        errors.text().find(
            "Cannot use the PrusaSlicer 2.x configuration: The printer preset \"My Ender\" of PrusaSlicer 2.x is for "
            "the printer model \"NO_SUCH_PRINTER\" by CREALITY, for which PrusaSlicer 3.0 has no printer profile. To "
            "slice with a printer of PrusaSlicer 3.0, give a printer, a print and a material profile "
            "(--printer-profile, --print-profile, --material-profile) instead of this configuration.\n"
        )
        != std::string::npos
    );
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE(
    "CLI refuses a PrusaSlicer 2.x configuration without a printer model",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // A custom printer (#658).
    write_file(
        printer_path,
        "printer_settings_id = My Printer\nprinter_model = \nprinter_notes = \n"
    );

    const ErrorOutput errors;
    CHECK(
        run_cli(make_legacy_params(
            {data_path("legacy_2_9_7_mk4s_full.ini"), printer_path},
            cube_stl_path,
            gcode_path
        ))
        == EXIT_FAILURE
    );
    INFO(errors.text());
    CHECK(
        errors.text().find(
            "Cannot use the PrusaSlicer 2.x configuration: The printer preset \"My Printer\" of PrusaSlicer 2.x names "
            "no printer model (a custom printer), so PrusaSlicer 3.0 has no printer profile for it. To slice with a "
            "printer of PrusaSlicer 3.0, give a printer, a print and a material profile"
        )
        != std::string::npos
    );
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE("CLI refuses a PrusaSlicer 2.x configuration with fewer extruders than its printer", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // The Prusa XL 2T has two tools, the configuration one nozzle.
    write_file(printer_path, "printer_model = XL2IS\n");

    const ErrorOutput errors;
    CHECK(
        run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), printer_path}, cube_stl_path, gcode_path))
        == EXIT_FAILURE
    );
    CHECK(errors.text().find("Cannot use the PrusaSlicer 2.x configuration for the printer model \"XL2IS\"")
          != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE("CLI refuses a PrusaSlicer 2.x configuration with more filaments than its printer", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path override_path = temp_dir.path() / "override.ini";

    SECTION("more filament selections than extruders, unnamed")
    {
        // Two filament names with the one extruder of the MK4S (one filament slot) and no printer
        // preset name.
        write_file(override_path, "printer_settings_id = \nfilament_settings_id = \"Prusament PLA\";\"Prusament PETG\"\n");

        const ErrorOutput errors;
        CHECK(
            run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), override_path}, cube_stl_path, gcode_path))
            == EXIT_FAILURE
        );
        // What the configuration lists and what the user can do (#695).
        CHECK(errors.text().find("The configuration lists 2 filaments.") != std::string::npos);
        CHECK(errors.text().find("which has 1 filament slot, so it cannot be loaded.") != std::string::npos);
        CHECK(errors.text().find("Select 1 or fewer filaments in PrusaSlicer 2.x") != std::string::npos);
        CHECK(errors.text().find("set Extruders") == std::string::npos);
        CHECK(errors.text().find("\"\"") == std::string::npos);
        CHECK_FALSE(fs::exists(gcode_path));
    }
    SECTION("more extruders than slots, named")
    {
        // A two-extruder printer preset "MMU" based on the MK4S.
        write_file(
            override_path,
            "printer_settings_id = MMU\nnozzle_diameter = 0.4,0.4\n"
            "filament_settings_id = \"Prusament PLA\";\"Prusament PETG\"\n"
        );

        const ErrorOutput errors;
        CHECK(
            run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), override_path}, cube_stl_path, gcode_path))
            == EXIT_FAILURE
        );
        CHECK(errors.text().find("The configuration of the printer preset \"MMU\" lists 2 filaments.") != std::string::npos);
        CHECK(errors.text().find("which has 1 filament slot, so it cannot be loaded.") != std::string::npos);
        CHECK(errors.text().find("set Extruders to 1 or fewer in PrusaSlicer 2.x") != std::string::npos);
        CHECK(errors.text().find("reassign any objects that use the removed extruders to the remaining ones") != std::string::npos);
        CHECK_FALSE(fs::exists(gcode_path));
    }
}

TEST_CASE("CLI refuses a PrusaSlicer 2.x printer whose nozzle its model does not offer", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // A user printer of PrusaSlicer 2.x based on the Original Prusa MINI 0.25 variant with a 0.2 mm
    // nozzle, which the vendor profile of the MINI does not have (#705). It aborted the import.
    write_file(
        printer_path,
        "printer_settings_id = MINI 0.2 brass\nprinter_model = MINI\nprinter_variant = 0.25\n"
        "nozzle_diameter = 0.2\n"
    );

    const ErrorOutput errors;
    CHECK(
        run_cli(make_legacy_params({data_path("legacy_2_9_7_mk4s_full.ini"), printer_path}, cube_stl_path, gcode_path))
        == EXIT_FAILURE
    );
    CHECK(errors.text().find("Cannot use the PrusaSlicer 2.x configuration for the printer model \"MINI\"")
          != std::string::npos);
    CHECK(errors.text().find("has no 0.2 mm standard flow nozzle (extruder 1)") != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE(
    "CLI slices a PrusaSlicer 2.x single extruder multi-material printer with its MMU",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // A user printer of PrusaSlicer 2.x on the Original Prusa i3 MK3S with single extruder multi
    // material switched on and three filaments; the infill is printed with the second one. The
    // printer model of the MK3S has one filament slot, its MMU3 five (#695).
    write_file(
        printer_path,
        "printer_settings_id = My MK3S MMU\nprinter_model = MK3S\n"
        "printer_notes = PRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_MK3\\n\n"
        "inherits_cummulative = ;;;;\"Original Prusa i3 MK3S & MK3S+\"\n"
        "nozzle_diameter = 0.4,0.4,0.4\nsingle_extruder_multi_material = 1\n"
        "filament_settings_id = \"Prusament PLA\";\"Prusament PETG\";\"Prusament PLA\"\n"
        "infill_extruder = 2\nwipe_tower = 1\n"
    );

    const ErrorOutput errors;
    const int result = run_cli(make_legacy_params(
        {data_path("legacy_2_9_7_mk4s_full.ini"), printer_path},
        cube_stl_path,
        gcode_path
    ));
    INFO(errors.text());
    REQUIRE(result == EXIT_SUCCESS);
    REQUIRE(fs::is_regular_file(gcode_path));
    CHECK(
        errors.text().find(
            "PrusaSlicer 3.0 loads the printer preset \"My MK3S MMU\" (printer model MK3S, single extruder multi "
            "material with 3 filaments) as Prusa MK3S & MK3S+ MMU3 0.4. It names no multi-material unit, so "
            "the newest one for its printer model is used. If the printer has another multi-material unit, switch the "
            "printer to Prusa MK3S & MK3S+ MMU2S 0.4."
        )
        != std::string::npos
    );

    // The G-code is for the five filament slots of the MMU3, with the tool changes of the filaments.
    const std::map<std::string, std::string> actual{read_config_block(gcode_path)};
    REQUIRE(actual.count("filament_type") > 0);
    CHECK(std::ranges::count(actual.at("filament_type"), ';') == 4);
    CHECK(actual.at("nozzle_diameter") == "0.4,0.4,0.4,0.4,0.4");
    boost::nowide::ifstream gcode(gcode_path.string());
    std::size_t tool_changes{0};
    for (std::string line; std::getline(gcode, line);)
        if (line == "T1")
            ++tool_changes;
    CHECK(tool_changes > 0);
}

TEST_CASE(
    "CLI refuses a PrusaSlicer 2.x single extruder multi-material printer that changes the filament by hand",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // As above, but its tool change G-code (escaped as PrusaSlicer 2.x writes it) changes the
    // filament with M600: the printer has no multi-material unit (#695).
    write_file(
        printer_path,
        "printer_settings_id = My MK3S M600\nprinter_model = MK3S\n"
        "printer_notes = PRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_MK3\\n\n"
        "inherits_cummulative = ;;;;\"Original Prusa i3 MK3S & MK3S+\"\n"
        "nozzle_diameter = 0.4,0.4,0.4\nsingle_extruder_multi_material = 1\n"
        "toolchange_gcode = ; change the filament by hand\\nG1 E-2 F2400\\nM600\\nG1 E2 F2400\n"
        "filament_settings_id = \"Prusament PLA\";\"Prusament PETG\";\"Prusament PLA\"\n"
    );

    const ErrorOutput errors;
    const int result = run_cli(make_legacy_params(
        {data_path("legacy_2_9_7_mk4s_full.ini"), printer_path},
        cube_stl_path,
        gcode_path
    ));
    INFO(errors.text());
    CHECK(result == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(gcode_path));
    CHECK(
        errors.text().find(
            "The configuration of the printer preset \"My MK3S M600\" lists 3 filaments. PrusaSlicer 3.0 loads it as "
            "Prusa MK3S & MK3S+ 0.4, which has 1 filament slot, so it cannot be loaded. Its tool change G-code "
            "changes the filament by hand (M600). In PrusaSlicer 3.0, print with one filament and use color "
            "changes instead: set Extruders to 1 in PrusaSlicer 2.x (Printer Settings > General > Capabilities, "
            "in Expert mode) and save a copy of the project or export the configuration again."
        )
        != std::string::npos
    );
    CHECK(errors.text().find("MMU3") == std::string::npos);
}

TEST_CASE(
    "CLI slices a PrusaSlicer 2.x single extruder multi-material printer with its custom purge volumes",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path printer_path  = temp_dir.path() / "printer.ini";
    // Two filaments with a custom purge volume matrix of 2x2 [from][to]; the printer is loaded with
    // the 5 slots of the MMU3 (#695). The infill uses the second filament, with a wipe tower.
    write_file(
        printer_path,
        "printer_settings_id = My MK3S MMU\nprinter_model = MK3S\n"
        "printer_notes = PRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_MK3\\n\n"
        "inherits_cummulative = ;;;\"Original Prusa i3 MK3S & MK3S+\"\n"
        "nozzle_diameter = 0.4,0.4\nsingle_extruder_multi_material = 1\n"
        "filament_settings_id = \"Prusament PLA\";\"Prusament PETG\"\n"
        "wiping_volumes_matrix = 0,70,80,0\nwiping_volumes_use_custom_matrix = 1\n"
        "infill_extruder = 2\nwipe_tower = 1\n"
    );

    const ErrorOutput errors;
    const int result = run_cli(make_legacy_params(
        {data_path("legacy_2_9_7_mk4s_full.ini"), printer_path},
        cube_stl_path,
        gcode_path
    ));
    INFO(errors.text());
    REQUIRE(result == EXIT_SUCCESS);
    REQUIRE(fs::is_regular_file(gcode_path));
    CHECK(errors.text().find("as Prusa MK3S & MK3S+ MMU3 0.4.") != std::string::npos);

    // A row per slot; the purge volumes of the two filaments are kept.
    const std::map<std::string, std::string> actual{read_config_block(gcode_path)};
    REQUIRE(actual.count("wiping_volumes_matrix") > 0);
    std::vector<std::string> values;
    std::stringstream matrix{actual.at("wiping_volumes_matrix")};
    for (std::string value; std::getline(matrix, value, ',');)
        values.push_back(value);
    REQUIRE(values.size() == 25);
    CHECK(std::stod(values[0]) == 0.);
    CHECK(std::stod(values[1]) == 70.);
    CHECK(std::stod(values[5]) == 80.);
    CHECK(std::stod(values[6]) == 0.);
    CHECK(std::stod(values[24]) == 0.);
    boost::nowide::ifstream gcode(gcode_path.string());
    std::size_t tool_changes{0};
    for (std::string line; std::getline(gcode, line);)
        if (line == "T1")
            ++tool_changes;
    CHECK(tool_changes > 0);
}

namespace {

// The 3MF of PrusaSlicer 2.x with 5 extruders, with these values of its configuration set as a
// PrusaSlicer 2.x MK3S with single extruder multi material saves them.
fs::path write_semm_3mf(const fs::path& path, const std::map<std::string, std::string>& values)
{
    using Biz::Algorithms::ZipArchive;
    const fs::path original_path{data_path("fdm_roundtrip1.3mf")};
    std::vector<std::pair<std::string, std::string>> entries;
    {
        ZipArchive original = ZipArchive::open(original_path.string(), ZipArchive::Mode::Read);
        REQUIRE(original.is_open());
        for (int i = 0; i < original.get_num_files(); ++i) {
            std::string name;
            REQUIRE(original.get_filename(i, name));
            const std::optional<std::string> content{read_zip_entry(original_path, name)};
            REQUIRE(content.has_value());
            entries.emplace_back(name, *content);
        }
    }
    ZipArchive writer = ZipArchive::open(path.string(), ZipArchive::Mode::Write);
    REQUIRE(writer.is_open());
    for (auto& [name, content] : entries) {
        if (name == "Metadata/Slic3r_PE.config") {
            std::map<std::string, std::string> all{
                {"printer_model", "MK3S"},
                {"printer_settings_id", "My MK3S"},
                {"printer_notes", ""},
                {"single_extruder_multi_material", "1"},
            };
            for (const auto& [key, value] : values)
                all[key] = value;
            for (const auto& [key, value] : all) {
                const std::string line_start{"\n; " + key + " = "};
                const std::size_t begin{content.find(line_start)};
                REQUIRE(begin != std::string::npos);
                const std::size_t value_begin{begin + line_start.size()};
                content.replace(value_begin, content.find('\n', value_begin) - value_begin, value);
            }
        }
        REQUIRE(writer.add_entry(name, content.data(), content.size()));
    }
    REQUIRE(writer.close());
    return path;
}

App::InitParams make_export_3mf_params(const fs::path& model_path, const fs::path& output_path)
{
    App::InitParams params;
    params.input.input_files.push_back(model_path.string());
    params.action.export_3mf = true;
    params.misc.output       = output_path.string();
    return params;
}

} // namespace

TEST_CASE("CLI tells which multi-material unit a PrusaSlicer 2.x project is loaded with", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path project_path = write_semm_3mf(temp_dir.path() / "semm.3mf", {});
    const fs::path output_path  = temp_dir.path() / "out.3mf";

    const ErrorOutput errors;
    const int result = run_cli(make_export_3mf_params(project_path, output_path));
    INFO(errors.text());
    CHECK(result == EXIT_SUCCESS);
    CHECK(
        errors.text().find(
            "semm.3mf: PrusaSlicer 3.0 loads the printer preset \"My MK3S\" (printer model MK3S, single extruder "
            "multi material with 5 filaments) as Prusa MK3S & MK3S+ MMU3 0.4. It names no multi-material unit, so "
            "the newest one for its printer model is used. If the printer has another multi-material unit, switch "
            "the printer to Prusa MK3S & MK3S+ MMU2S 0.4."
        )
        != std::string::npos
    );
}

TEST_CASE(
    "CLI refuses a PrusaSlicer 2.x project of a printer that changes the filament by hand",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path project_path = write_semm_3mf(
        temp_dir.path() / "semm-m600.3mf",
        {{"toolchange_gcode", "G1 E-2 F2400\\nM600\\nG1 E2 F2400"}}
    );
    const fs::path output_path = temp_dir.path() / "out.3mf";

    const ErrorOutput errors;
    const int result = run_cli(make_export_3mf_params(project_path, output_path));
    INFO(errors.text());
    CHECK(result == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(output_path));
    CHECK(
        errors.text().find(
            "Its tool change G-code changes the filament by hand (M600). In PrusaSlicer 3.0, print with one "
            "filament and use color changes instead"
        )
        != std::string::npos
    );
    CHECK(errors.text().find("MMU3") == std::string::npos);
}

TEST_CASE(
    "CLI refuses a PrusaSlicer 2.x project of a printer without a profile, and slices its geometry with profiles",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    // A printer of another vendor (#658).
    const fs::path project_path = write_semm_3mf(
        temp_dir.path() / "ender.3mf",
        {{"printer_model", "ENDER3V2"},
         {"printer_settings_id", "Ender Dev"},
         {"printer_notes", "PRINTER_VENDOR_CREALITY\\nPRINTER_MODEL_ENDER3V2\\n"},
         {"single_extruder_multi_material", "0"}}
    );
    const fs::path output_path = temp_dir.path() / "out.3mf";

    {
        const ErrorOutput errors;
        const int result = run_cli(make_export_3mf_params(project_path, output_path));
        INFO(errors.text());
        CHECK(result == EXIT_FAILURE);
        CHECK_FALSE(fs::exists(output_path));
        CHECK(
            errors.text().find(
                "ender.3mf: Loading file failed: The printer preset \"Ender Dev\" of PrusaSlicer 2.x is for the "
                "printer model \"ENDER3V2\" by CREALITY, for which PrusaSlicer 3.0 has no printer profile. To slice "
                "its objects with a printer of PrusaSlicer 3.0, load only its geometry: with File > Import > Import "
                "STL/3MF in the application, or in the command line by giving a printer, a print and a material "
                "profile (--printer-profile, --print-profile, --material-profile).\n"
            )
            != std::string::npos
        );
    }

    // The way out of the command line: the geometry with a printer of PrusaSlicer 3.0.
    const fs::path gcode_path = temp_dir.path() / "ender.gcode";
    App::InitParams params    = make_params(resolved_profile_sets().front());
    params.input.input_files.push_back(project_path.string());
    params.action.export_gcode = true;
    params.misc.output         = gcode_path.string();
    const ErrorOutput errors;
    const int result = run_cli(std::move(params));
    INFO(errors.text());
    CHECK(result == EXIT_SUCCESS);
    CHECK(fs::is_regular_file(gcode_path));
}

TEST_CASE("CLI reports a PrusaSlicer 2.x configuration that cannot be read", "[cli][legacy_config]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path config_path   = temp_dir.path() / "config.ini";
    // No printer technology.
    write_file(config_path, "layer_height = 0.2\n");

    const ErrorOutput errors;
    CHECK(run_cli(make_legacy_params({config_path}, cube_stl_path, gcode_path)) == EXIT_FAILURE);
    CHECK(errors.text().find("Error while importing the PrusaSlicer 2.x configuration") != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE(
    "CLI refuses a PrusaSlicer 2.x configuration marked as written by PrusaSlicer 3.0",
    "[cli][legacy_config]"
)
{
    // Fork-Issue #738: only the generator line names PrusaSlicer 3.0.
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path config_path   = temp_dir.path() / "marked_3_0.ini";
    std::string content;
    {
        boost::nowide::ifstream
            file(data_path("legacy_2_9_7_mk4s_e2e.ini").string(), std::ios::binary);
        REQUIRE(bool(file));
        std::ostringstream text;
        text << file.rdbuf();
        content = text.str();
    }
    const std::string marked_2_9_7{"# generated by PrusaSlicer 2.9.7 "};
    REQUIRE(content.starts_with(marked_2_9_7));
    content.replace(0, marked_2_9_7.size(), "# generated by PrusaSlicer 3.0.0-alpha1 ");
    write_file(config_path, content);

    const ErrorOutput errors;
    CHECK(run_cli(make_legacy_params({config_path}, cube_stl_path, gcode_path)) == EXIT_FAILURE);
    CHECK(
        errors.text().find("Error while importing the PrusaSlicer 2.x configuration")
        != std::string::npos
    );
    CHECK(errors.text().find("its options are those of PrusaSlicer 2.x") != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE(
    "CLI slices a configuration with a key new in PrusaSlicer 3.0 and the 2.x filament times",
    "[cli][legacy_config]"
)
{
    // Fork-Issue #738: without a generator line, the key makes it a configuration of PrusaSlicer
    // 3.0, not migrated from 2.x.
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path key_path      = temp_dir.path() / "key_of_3_0.ini";
    write_file(key_path, "first_layer_solid_infill_speed = 30\n");

    const ErrorOutput errors;
    CHECK(
        run_cli(make_legacy_params(
            {data_path("legacy_2_9_7_mk4s_e2e.ini"), key_path},
            cube_stl_path,
            gcode_path
        ))
        == EXIT_FAILURE
    );
    CHECK(errors.text().find("cannot be loaded together") != std::string::npos);

    // Fork-Issue #774: in one file with the generator line of PrusaSlicer 2.x, migrated from 2.x
    // and the key of 3.0 kept, with a warning.
    std::string content;
    {
        boost::nowide::ifstream
            file(data_path("legacy_2_9_7_mk4s_e2e.ini").string(), std::ios::binary);
        REQUIRE(bool(file));
        std::ostringstream text;
        text << file.rdbuf();
        content = text.str();
    }
    const fs::path config_path = temp_dir.path() / "with_key_of_3_0.ini";
    write_file(config_path, content + "\nfirst_layer_solid_infill_speed = 30\n");
    CHECK(run_cli(make_legacy_params({config_path}, cube_stl_path, gcode_path)) == EXIT_SUCCESS);
    INFO(errors.text());
    REQUIRE(fs::exists(gcode_path));
    CHECK(
        errors.text().find(
            "check: first_layer_solid_infill_speed = 30 -> first_layer_solid_infill_speed = 30. "
            "The configuration says in its first line that PrusaSlicer 2.x wrote it, but "
            "PrusaSlicer 2.x did not have this option."
        )
        != std::string::npos
    );
    const std::map<std::string, std::string> actual{read_config_block(gcode_path)};
    CHECK(actual.at("filament_change_time") == "10.5");
    CHECK(actual.at("first_layer_solid_infill_speed") == "30");
}
