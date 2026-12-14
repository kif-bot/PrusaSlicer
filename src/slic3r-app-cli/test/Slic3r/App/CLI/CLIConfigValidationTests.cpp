#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>

// The CLI checks the composite configuration before it slices, as PrusaSlicer 2.9.7 did. The
// values come from a configuration of PrusaSlicer 2.9.7 (test data legacy_2_9_7_mk4s_full.ini, the
// system presets of the Original Prusa MK4S) and a second configuration that changes one value.

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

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

struct SliceResult
{
    int exit_code{-1};
    std::string errors;
    bool gcode_written{false};
};

/**
 * @brief Slices a 20 mm cube with the MK4S configuration of PrusaSlicer 2.9.7 and @p values, a
 * PrusaSlicer 2.x configuration with "key = value" lines, on top of it.
 */
SliceResult slice_with(const std::string& values, const unsigned duplicates = 1)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path values_path   = temp_dir.path() / "values.ini";
    {
        boost::nowide::ofstream file(values_path.string(), std::ios::binary);
        file << "binary_gcode = 0\n" << values;
    }

    App::InitParams params;
    params.input.config_files.push_back(
        (fs::path(CLI_TEST_DATA_DIR) / "legacy_2_9_7_mk4s_full.ini").string()
    );
    params.input.config_files.push_back(values_path.string());
    params.input.input_files.push_back(cube_stl_path.string());
    if (duplicates > 1) {
        params.transform.duplicate = duplicates;
    }
    params.action.export_gcode = true;
    params.misc.output         = gcode_path.string();

    SliceResult result;
    const ErrorOutput errors;
    result.exit_code     = App::CLI::run(params);
    result.errors        = errors.text();
    result.gcode_written = fs::exists(gcode_path);
    return result;
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("CLI slices the PrusaSlicer 2.9.7 configuration it validates", "[cli][config_validation]")
{
    const SliceResult result{slice_with("")};
    INFO(result.errors);
    CHECK(result.exit_code == EXIT_SUCCESS);
    CHECK(result.gcode_written);
}

TEST_CASE(
    "CLI slices a PrusaSlicer 2.9.7 configuration with a placeholder width of a disabled wipe tower",
    "[cli][config_validation]"
)
{
    const SliceResult result{slice_with("wipe_tower = 0\nwipe_tower_width = 0\n")};
    INFO(result.errors);
    CHECK(result.exit_code == EXIT_SUCCESS);
    CHECK(result.gcode_written);
}

TEST_CASE("CLI refuses a zero bridge flow ratio instead of aborting", "[cli][config_validation]")
{
    const SliceResult result{slice_with("bridge_flow_ratio = 0\n")};
    INFO(result.errors);
    CHECK(result.exit_code == EXIT_FAILURE);
    CHECK(contains(result.errors, "A setting must be greater than zero."));
    CHECK(contains(result.errors, "bridge_flow_ratio"));
    CHECK_FALSE(result.gcode_written);
}

TEST_CASE("CLI refuses a zero extruder clearance", "[cli][config_validation]")
{
    for (const std::string key : {"extruder_clearance_radius", "extruder_clearance_height"}) {
        INFO(key);
        const SliceResult result{slice_with("complete_objects = 1\n" + key + " = 0\n", 2)};
        INFO(result.errors);
        CHECK(result.exit_code == EXIT_FAILURE);
        CHECK(contains(result.errors, "A setting must be greater than zero."));
        CHECK(contains(result.errors, key));
        CHECK_FALSE(result.gcode_written);
    }
}

TEST_CASE("CLI refuses an extrusion multiplier that is not positive", "[cli][config_validation]")
{
    for (const std::string value : {"-1", "0"}) {
        INFO(value);
        const SliceResult result{slice_with("extrusion_multiplier = " + value + "\n")};
        INFO(result.errors);
        CHECK(result.exit_code == EXIT_FAILURE);
        CHECK(contains(result.errors, "A setting must be greater than zero."));
        CHECK(contains(result.errors, "extrusion_multiplier"));
        CHECK_FALSE(result.gcode_written);
    }
}

TEST_CASE("CLI refuses values out of the range of their definitions", "[cli][config_validation]")
{
    struct Case
    {
        std::string values;
        std::string key;
        std::string message;
    };

    const std::vector<Case> cases{
        {"perimeters = -2\n", "perimeters", "Allowed range: 0 to 10000"},
        {"infill_every_layers = 0\n", "infill_every_layers", "Minimum: 1"},
        {"extrusion_multiplier = 3\n", "extrusion_multiplier", "Maximum: 2"},
        {"filament_diameter = 0.2\n",
         "filament_diameter",
         "Filament diameter must be at least 1 mm."},
        // The checks of the organic supports computed a flow from the width, it threw.
        {"support_material = 1\n"
         "support_material_auto = 1\n"
         "support_material_style = organic\n"
         "support_material_extrusion_width = -0.5\n",
         "support_material_extrusion_width",
         "Minimum: 0"},
        {"fill_density = 100%\nfill_pattern = lightning\n",
         "fill_pattern",
         "The selected fill pattern is not supposed to work at 100% density."},
        // A percentage of an automatic speed resolves to zero; 2.x checked the percentage.
        {"solid_infill_speed = 0\nfirst_layer_infill_speed = -10%\n",
         "first_layer_solid_infill_speed",
         "Minimum: 0"},
    };
    for (const Case& c : cases) {
        INFO(c.values);
        const SliceResult result{slice_with(c.values)};
        INFO(result.errors);
        CHECK(result.exit_code == EXIT_FAILURE);
        CHECK(contains(result.errors, c.message));
        CHECK(contains(result.errors, c.key));
        CHECK_FALSE(result.gcode_written);
    }
}

TEST_CASE(
    "CLI warns about a first layer extrusion width above 10 times the nozzle diameter and slices",
    "[cli][config_validation]"
)
{
    // 2.x refused it; it may still print, so it is a warning since #224.
    const SliceResult result{slice_with("first_layer_extrusion_width = 5\n")};
    INFO(result.errors);
    CHECK(result.exit_code == EXIT_SUCCESS);
    CHECK(contains(
        result.errors, "Warning: Extrusion width is unusually large for the nozzle diameter"
    ));
    CHECK(contains(result.errors, "first_layer_extrusion_width"));
    CHECK(result.gcode_written);
}
