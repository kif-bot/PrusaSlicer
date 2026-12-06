#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Launcher/ReadCLI.hpp"

#include <string>
#include <vector>

#include <CLI/CLI.hpp>

using Slic3r::App::InitParams;

namespace {

/**
 * @brief Parses the command line @p arguments (without the program name) like the launcher does.
 */
InitParams read_arguments(std::vector<std::string> arguments)
{
    arguments.insert(arguments.begin(), "prusa-slicer");
    std::vector<char*> argv;
    for (std::string& argument : arguments) {
        argv.push_back(argument.data());
    }

    CLI::App app{"PrusaSlicer", "prusa-slicer"};
    return Slic3r::App::Launcher::read_cli(app, "test", static_cast<int>(argv.size()), argv.data());
}

} // namespace

TEST_CASE("--bed takes one comma-separated argument", "[cli]")
{
    SECTION("A single bed before an input file")
    {
        const InitParams params = read_arguments({"--export-gcode", "--bed", "2", "project.3mf"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<uint32_t>{2});
        CHECK(params.input.input_files == std::vector<std::string>{"project.3mf"});
    }

    SECTION("Several beds before an input file")
    {
        const InitParams params = read_arguments({"--export-gcode", "--bed", "1,2", "project.3mf"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<uint32_t>{1, 2});
        CHECK(params.input.input_files == std::vector<std::string>{"project.3mf"});
    }

    SECTION("Several beds with an equal sign before an input file")
    {
        const InitParams params = read_arguments({"--export-gcode", "--bed=1,2", "project.3mf"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<uint32_t>{1, 2});
        CHECK(params.input.input_files == std::vector<std::string>{"project.3mf"});
    }

    SECTION("Bed numbers are 1-based")
    {
        const InitParams params = read_arguments({"--export-gcode", "--bed", "0", "project.3mf"});
        REQUIRE(params.exit_code.has_value());
        CHECK(params.exit_code.value() != 0);
    }
}
