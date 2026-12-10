#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

/**
 * @brief --gcode-substitutions as the command line converts the given values.
 */
App::ConfigOptionValue gcode_substitutions(const std::vector<std::string>& values)
{
    App::ConfigOptionValue result;
    result.option    = "--gcode-substitutions";
    result.key       = "gcode_substitutions";
    result.arguments = values;
    result.convert   = std::make_shared<const App::ConfigOptionConversion>(
        [](const Domain::PrinterTechnology, const std::vector<std::string>& arguments, bool)
            -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            const Domain::ConfigPackFDM config_pack;
            Domain::ConfigItem item{*config_pack.print.items.find("gcode_substitutions")};
            item.set(arguments);
            return item;
        }
    );
    return result;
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

} // namespace

TEST_CASE("CLI reports invalid G-code substitutions", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "print.gcode";

    App::InitParams slice_params = make_params(resolved_profile_sets().front());
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = gcode_path.string();

    std::string expected_detail;
    SECTION("A number of values that is not a multiple of four")
    {
        slice_params.config_options.push_back(gcode_substitutions({"a", "b", "", "", "c"}));
        expected_detail = "but the number of values is 5.";
    }
    SECTION("An invalid regular expression")
    {
        slice_params.config_options.push_back(gcode_substitutions({"(", "", "r", ""}));
        expected_detail = "The regular expression of substitution 1 is invalid";
    }

    const ErrorOutput errors;
    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    INFO(errors.text());
    CHECK(errors.text().find("Invalid G-code substitutions.") != std::string::npos);
    CHECK(errors.text().find(expected_detail) != std::string::npos);
    CHECK(errors.text().find("gcode_substitutions") != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE(
    "CLI reports invalid G-code substitutions of a PrusaSlicer 2.x configuration",
    "[cli][legacy_config]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "cube.gcode";
    const fs::path print_path    = temp_dir.path() / "print.ini";
    {
        boost::nowide::ofstream file(print_path.string(), std::ios::binary);
        file << "gcode_substitutions = \"G1\";\"G0\"\n";
    }

    App::InitParams params;
    params.input.config_files.push_back(
        (fs::path(CLI_TEST_DATA_DIR) / "legacy_2_9_7_mk4s_full.ini").string()
    );
    params.input.config_files.push_back(print_path.string());
    params.input.input_files.push_back(cube_stl_path.string());
    params.action.export_gcode = true;
    params.misc.output         = gcode_path.string();

    const ErrorOutput errors;
    CHECK(App::CLI::run(params) == EXIT_FAILURE);
    INFO(errors.text());
    CHECK(errors.text().find("Invalid G-code substitutions.") != std::string::npos);
    CHECK(errors.text().find("but the number of values is 2.") != std::string::npos);
    CHECK_FALSE(fs::exists(gcode_path));
}
