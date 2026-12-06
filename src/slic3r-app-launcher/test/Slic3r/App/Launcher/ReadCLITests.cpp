#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Launcher/ReadCLI.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/Percentage.hpp"

#include <CLI/CLI.hpp>

#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

using namespace Slic3r;
using Slic3r::App::BedSelection;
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
        CHECK(params.misc.beds == std::vector<BedSelection>{{std::nullopt, 2}});
        CHECK(params.input.input_files == std::vector<std::string>{"project.3mf"});
    }

    SECTION("Several beds before an input file")
    {
        const InitParams params = read_arguments({"--export-gcode", "--bed", "1,2", "project.3mf"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<BedSelection>{{std::nullopt, 1}, {std::nullopt, 2}});
        CHECK(params.input.input_files == std::vector<std::string>{"project.3mf"});
    }

    SECTION("Several beds with an equal sign before an input file")
    {
        const InitParams params = read_arguments({"--export-gcode", "--bed=1,2", "project.3mf"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<BedSelection>{{std::nullopt, 1}, {std::nullopt, 2}});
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

TEST_CASE("--bed takes beds of printers given by name", "[cli]")
{
    const auto read_beds = [](const std::vector<std::string>& bed_arguments)
    {
        std::vector<std::string> arguments{"--export-gcode"};
        for (const std::string& bed_argument : bed_arguments) {
            arguments.push_back("--bed");
            arguments.push_back(bed_argument);
        }
        arguments.push_back("project.3mf");
        return read_arguments(arguments);
    };

    SECTION("A printer name and a bed number")
    {
        const InitParams params = read_beds({"MK4:2"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<BedSelection>{{"MK4", 2}});
        CHECK(params.input.input_files == std::vector<std::string>{"project.3mf"});
    }

    SECTION("Plain bed numbers and beds of printers")
    {
        const InitParams params = read_beds({"1,Original Prusa MK4:2, XL 5T : 3"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.misc.beds
            == std::vector<BedSelection>{{std::nullopt, 1}, {"Original Prusa MK4", 2}, {"XL 5T", 3}}
        );
    }

    SECTION("A printer name may contain colons and spaces")
    {
        const InitParams params = read_beds({"Bench: left:1,Bench: right side :2"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.misc.beds
            == std::vector<BedSelection>{{"Bench: left", 1}, {"Bench: right side", 2}}
        );
    }

    SECTION("Every comma separates two beds")
    {
        const InitParams params = read_beds({"Line:1, XL:1"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.beds == std::vector<BedSelection>{{"Line", 1}, {"XL", 1}});

        const InitParams numbers = read_beds({"1, XL:1"});
        REQUIRE_FALSE(numbers.exit_code.has_value());
        CHECK(numbers.misc.beds == std::vector<BedSelection>{{std::nullopt, 1}, {"XL", 1}});
    }

    SECTION("--bed may be given several times")
    {
        const InitParams params = read_beds({"Left:1", "Right:1,2", "Left:2"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.misc.beds
            == std::vector<BedSelection>{{"Left", 1}, {"Right", 1}, {std::nullopt, 2}, {"Left", 2}}
        );
    }

    SECTION("Invalid beds are an error")
    {
        for (const std::string& bed_argument :
             {"MK4:0",
              "MK4:",
              ":1",
              "MK4",
              "1,",
              ",1",
              "1,,2",
              "1, ,2",
              "",
              "MK4:-1",
              "MK4:4294967296",
              "1,MK4",
              "Bench, left:1",
              "010",
              "MK4:010",
              "0x10"})
        {
            const InitParams params = read_beds({bed_argument});
            INFO(bed_argument);
            REQUIRE(params.exit_code.has_value());
            CHECK(params.exit_code.value() != 0);
        }
    }
}

namespace {

/**
 * @brief Returns the values of --print-profile, one per occurrence.
 */
std::vector<std::string> print_profiles(const InitParams& params)
{
    return params.input.print_profile_presets;
}

/**
 * @brief Returns the values of --printer-profile, one per occurrence.
 */
std::vector<std::string> printer_profiles(const InitParams& params)
{
    return params.input.printer_profile_presets;
}

} // namespace

TEST_CASE("Profile options keep one value per occurrence", "[cli]")
{
    using Values = std::vector<std::string>;

    SECTION("--printer-profile and --print-profile may be given once per printer")
    {
        const InitParams params = read_arguments(
            {"--printer-profile",
             "MK4:Original Prusa MK4",
             "--printer-profile",
             "XL:Original Prusa XL",
             "--print-profile",
             "MK4:0.20mm SPEED",
             "--print-profile",
             "XL:0.20mm SPEED",
             "project.3mf"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(printer_profiles(params) == Values{"MK4:Original Prusa MK4", "XL:Original Prusa XL"});
        CHECK(print_profiles(params) == Values{"MK4:0.20mm SPEED", "XL:0.20mm SPEED"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }

    SECTION("A material list is split by the CLI after the printer name")
    {
        const InitParams params = read_arguments(
            {"project.3mf",
             "--material-profile",
             "MK4:Prusament PLA,Prusament PETG",
             "--material-profile",
             "XL:Prusament ASA",
             "--tool-print-profile",
             "XL:T0,T1"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.input.material_profile_presets
            == Values{"MK4:Prusament PLA,Prusament PETG", "XL:Prusament ASA"}
        );
        CHECK(params.input.tool_profile_presets == Values{"XL:T0,T1"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }

    SECTION("The arguments of one occurrence are one list")
    {
        // As before, a list option takes the following arguments, an input file is given first.
        const InitParams params = read_arguments(
            {"model.stl", "--material-profile", "MK4:Prusament PLA", "Prusament PETG,Generic PLA"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.input.material_profile_presets
            == Values{"MK4:Prusament PLA,Prusament PETG,Generic PLA"}
        );
        CHECK(params.input.input_files == Values{"model.stl"});
    }

    SECTION("A printer or print profile is taken literally, also in brackets")
    {
        const InitParams params = read_arguments(
            {"--printer-profile",
             "[A,B]",
             "--print-profile",
             "[Draft]",
             "--print-profile",
             "MK4:[Draft]",
             "project.3mf"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(printer_profiles(params) == Values{"[A,B]"});
        CHECK(print_profiles(params) == Values{"[Draft]", "MK4:[Draft]"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }

    SECTION("A bracketed list is expanded as before")
    {
        const InitParams params = read_arguments(
            {"project.3mf",
             "--material-profile",
             "[Prusament PLA,Prusament PETG]",
             "--tool-print-profile",
             "[Draft]"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.input.material_profile_presets == Values{"Prusament PLA,Prusament PETG"});
        CHECK(params.input.tool_profile_presets == Values{"Draft"});
    }

    SECTION("\"{}\" and \"%%\" are profile names")
    {
        const InitParams params = read_arguments(
            {"project.3mf",
             "--print-profile",
             "{}",
             "--printer-profile",
             "%%",
             "--tool-print-profile",
             "{}",
             "--material-profile",
             "PLA",
             "%%",
             "PETG",
             "--material-profile",
             "MK4:%%"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(print_profiles(params) == Values{"{}"});
        CHECK(printer_profiles(params) == Values{"%%"});
        CHECK(params.input.tool_profile_presets == Values{"{}"});
        CHECK(params.input.material_profile_presets == Values{"PLA,%%,PETG", "MK4:%%"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }

    SECTION("\"{}\" followed by \"%%\" are two profile names")
    {
        const InitParams params = read_arguments(
            {"project.3mf", "--material-profile=PLA", "--material-profile={}", "%%"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.input.material_profile_presets == Values{"PLA", "{},%%"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }
}
