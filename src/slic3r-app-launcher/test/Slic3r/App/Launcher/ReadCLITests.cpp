#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Launcher/ReadCLI.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/Percentage.hpp"

#include <CLI/CLI.hpp>

#include <cstdlib>
#include <string>
#include <vector>

using namespace Slic3r;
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

App::InitParams read_cli(const std::vector<std::string>& args)
{
    std::vector<std::string> arguments{"prusa-slicer"};
    arguments.insert(arguments.end(), args.begin(), args.end());

    std::vector<char*> argv;
    for (std::string& argument : arguments) {
        argv.push_back(argument.data());
    }

    CLI::App app;
    return App::Launcher::read_cli(app, "test", static_cast<int>(argv.size()), argv.data());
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

TEST_CASE("CLI accepts a known enum value of a config option", "[cli]")
{
    const App::InitParams params = read_cli({"--support-material", "none"});

    CHECK_FALSE(params.exit_code.has_value());
    REQUIRE(params.config_overrides.size() == 1);
    CHECK(params.config_overrides.front().name() == "support_material");
    CHECK(params.config_overrides.front().get<Domain::SupportMode>() == Domain::SupportMode::None);
}

TEST_CASE("CLI rejects an unknown enum value of a config option", "[cli]")
{
    const App::InitParams params = read_cli({"--support-material", "off"});

    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code != EXIT_SUCCESS);
    CHECK(params.config_overrides.empty());
}

TEST_CASE("CLI rejects an unknown enum value in a list of a config option", "[cli]")
{
    const App::InitParams params = read_cli({"--tower-speed", "layer1,fastest"});

    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code != EXIT_SUCCESS);
    CHECK(params.config_overrides.empty());
}

TEST_CASE("CLI accepts a float or percentage config option", "[cli]")
{
    const App::InitParams params = read_cli({"--seam-gap-distance", "40%"});

    CHECK_FALSE(params.exit_code.has_value());
    REQUIRE(params.config_overrides.size() == 1);
    const auto value = params.config_overrides.front().get<Domain::FloatOrPercentage>();
    CHECK(value.is_percentage());
    CHECK(value.percentage().value == 40.);
}

TEST_CASE("CLI rejects a malformed number", "[cli]")
{
    std::vector<std::string> args;
    SECTION("float or percentage option")
    {
        args = {"--seam-gap-distance", "wide"};
    }
    SECTION("float or percentage option with garbage")
    {
        args = {"--seam-gap-distance", "40%%"};
    }
    SECTION("percentage option")
    {
        args = {"--scarf-seam-start-height", "half"};
    }
    SECTION("scale")
    {
        args = {"--scale", "big"};
    }
    SECTION("plugin key size")
    {
        args = {"plugin", "keygen", "-k", "large"};
    }

    const App::InitParams params = read_cli(args);

    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code != EXIT_SUCCESS);
    CHECK(params.config_overrides.empty());
}
