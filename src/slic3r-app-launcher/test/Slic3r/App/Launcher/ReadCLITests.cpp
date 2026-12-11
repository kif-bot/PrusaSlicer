#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/App/CLI/ConfigOptionSelection.hpp"
#include "Slic3r/App/Launcher/ReadCLI.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/Percentage.hpp"

#include <CLI/CLI.hpp>

#include <boost/filesystem.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <utility>
#include <sstream>
#include <variant>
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

/**
 * @brief Parses the command line @p args with an action loading the print data, whose printers
 * the configuration values may name.
 */
App::InitParams read_export_cli(const std::vector<std::string>& args)
{
    std::vector<std::string> arguments{"--export-gcode"};
    arguments.insert(arguments.end(), args.begin(), args.end());
    return read_cli(arguments);
}

/**
 * @brief Returns the arguments of @p option split as a value without a printer name.
 */
std::vector<std::string> split_arguments(const App::ConfigOptionValue& option)
{
    return option.split != nullptr ? (*option.split)(option.arguments, false) : option.arguments;
}

/**
 * @brief Converts the value of the only configuration option of @p params for a printer of
 * @p technology, the value given without a printer name.
 */
Domain::ConfigItem
convert_only_option(const App::InitParams& params, const Domain::PrinterTechnology technology)
{
    REQUIRE(params.config_options.size() == 1);
    const App::ConfigOptionValue& option = params.config_options.front();
    const tl::expected<std::optional<Domain::ConfigItem>, std::string> converted =
        (*option.convert)(technology, split_arguments(option), false);
    INFO((converted.has_value() ? std::string{} : converted.error()));
    REQUIRE(converted.has_value());
    REQUIRE(converted->has_value());
    return converted->value();
}

/**
 * @brief Reads the command line @p args and converts the values of the configuration options
 * given for the printer of the project of the printers @p printer_preset_names, none of which
 * holds objects, the first one selected.
 * @return The converted items, or the error of assigning or converting them.
 */
tl::expected<std::vector<Domain::ConfigItem>, std::string> convert_options(
    const std::vector<std::string>& args,
    const std::vector<std::string>& printer_preset_names
)
{
    const App::InitParams params = read_export_cli(args);
    REQUIRE_FALSE(params.exit_code.has_value());
    const tl::expected<App::AssignedConfigOptions, std::string> assigned =
        App::assign_config_options(params.config_options, printer_preset_names, {}, 0);
    if (!assigned.has_value()) {
        return tl::make_unexpected(assigned.error());
    }
    std::vector<Domain::ConfigItem> result;
    for (const App::PrinterConfigOptions& printer : assigned->printers) {
        for (const App::AssignedConfigOption& option : printer.options) {
            const tl::expected<std::optional<Domain::ConfigItem>, std::string> converted =
                (*option.option->convert)(
                    Domain::PrinterTechnology::FFF,
                    option.arguments,
                    option.named_printer
                );
            if (!converted.has_value()) {
                return tl::make_unexpected(converted.error());
            }
            REQUIRE(converted->has_value());
            result.push_back(converted->value());
        }
    }
    return result;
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
    const Domain::ConfigItem item = convert_only_option(params, Domain::PrinterTechnology::FFF);
    CHECK(item.name() == "support_material");
    CHECK(item.get<Domain::SupportMode>() == Domain::SupportMode::None);
}

TEST_CASE("CLI rejects an unknown enum value of a config option", "[cli]")
{
    const App::InitParams params = read_cli({"--support-material", "off"});

    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code != EXIT_SUCCESS);
    CHECK(params.config_options.empty());
}

TEST_CASE("CLI rejects an unknown enum value in a list of a config option", "[cli]")
{
    const App::InitParams params = read_cli({"--tower-speed", "layer1,fastest"});

    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code != EXIT_SUCCESS);
    CHECK(params.config_options.empty());
}

TEST_CASE("CLI accepts a float or percentage config option", "[cli]")
{
    const App::InitParams params = read_cli({"--seam-gap-distance", "40%"});

    CHECK_FALSE(params.exit_code.has_value());
    const auto value =
        convert_only_option(params, Domain::PrinterTechnology::FFF)
            .get<Domain::FloatOrPercentage>();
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
    CHECK(params.config_options.empty());
}

TEST_CASE("--help tells how to give an option for one printer of a project", "[cli]")
{
    std::string program = "prusa-slicer";
    std::vector<char*> argv{program.data()};
    CLI::App app;
    App::Launcher::read_cli(app, "test", static_cast<int>(argv.size()), argv.data());
    const std::string help = app.help();
    CHECK(help.find("<printer name>:<value>") != std::string::npos);
    CHECK(help.find("ends at the first colon") != std::string::npos);
    CHECK(help.find("A value starting with a colon names no printer") != std::string::npos);
    // The leading colon is the safe form for scripts (#585).
    // The help is wrapped, the phrases are within one line.
    CHECK(help.find("every value that may contain a colon as \":<value>\"") != std::string::npos);
    CHECK(help.find("is used with a warning") != std::string::npos);
    CHECK(help.find("that may contain a colon as \":<profile>\"") != std::string::npos);
    CHECK(help.find("--<flag>=<printer name>:<true|false>") != std::string::npos);
    CHECK(help.find("--output-filename-format is used for every printer") != std::string::npos);
}

TEST_CASE("CLI keeps a configuration value that may start with a printer name", "[cli]")
{
    SECTION("A value that converts after the printer name")
    {
        const App::InitParams params = read_export_cli({"--layer-height", "MK4:0.2"});
        CHECK_FALSE(params.exit_code.has_value());
        REQUIRE(params.config_options.size() == 1);
        CHECK(params.config_options.front().option == "--layer-height");
        CHECK(params.config_options.front().key == "layer_height");
        CHECK(params.config_options.front().arguments == std::vector<std::string>{"MK4:0.2"});
    }

    SECTION("A value given for several printers")
    {
        const App::InitParams params =
            read_export_cli({"--layer-height", "MK4:0.2", "--layer-height", "XL:0.3"});
        CHECK_FALSE(params.exit_code.has_value());
        REQUIRE(params.config_options.size() == 2);
        CHECK(params.config_options[1].arguments == std::vector<std::string>{"XL:0.3"});
    }

    SECTION("The arguments of a list as given on the command line")
    {
        const App::InitParams params =
            read_export_cli({"--machine-max-acceleration-extruding", "MK4:1000,1200", "1500"});
        CHECK_FALSE(params.exit_code.has_value());
        REQUIRE(params.config_options.size() == 1);
        CHECK(
            params.config_options.front().arguments
            == std::vector<std::string>{"MK4:1000,1200", "1500"}
        );
        CHECK(params.config_options.front().joins_values);
        CHECK(
            split_arguments(params.config_options.front())
            == std::vector<std::string>{"MK4:1000", "1200", "1500"}
        );
    }

    SECTION("A flag with a value")
    {
        const App::InitParams params = read_export_cli({"--gcode-comments=MK4:false"});
        CHECK_FALSE(params.exit_code.has_value());
        REQUIRE(params.config_options.size() == 1);
        CHECK(params.config_options.front().arguments == std::vector<std::string>{"MK4:false"});
    }
}

TEST_CASE(
    "CLI rejects a configuration value converting neither as a whole nor after a colon",
    "[cli]"
)
{
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{"--layer-height", "MK4:thick"},
          std::vector<std::string>{"--support-material", "MK4:off"},
          std::vector<std::string>{"--seam-gap-distance", "MK4:wide"}})
    {
        INFO(args.at(1));
        const App::InitParams params = read_cli(args);
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code != EXIT_SUCCESS);
        CHECK(params.config_options.empty());
    }
}

TEST_CASE("CLI converts a configuration value for the technology of its printer", "[cli]")
{
    const App::InitParams params = read_cli({"--layer-height", "0.05"});
    REQUIRE_FALSE(params.exit_code.has_value());
    CHECK(
        std::holds_alternative<Domain::FDMConfigLocation>(
            convert_only_option(params, Domain::PrinterTechnology::FFF).def().location
        )
    );
    CHECK(
        std::holds_alternative<Domain::SLAConfigLocation>(
            convert_only_option(params, Domain::PrinterTechnology::SLA).def().location
        )
    );

    // Options of the FFF printers only, the CLI tells a value naming an SLA printer apart.
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{"--gcode-comments"},
          std::vector<std::string>{"--gcode-flavor", "Resin:klipper"}})
    {
        INFO(args.front());
        const App::InitParams fff_params = read_export_cli(args);
        REQUIRE_FALSE(fff_params.exit_code.has_value());
        REQUIRE(fff_params.config_options.size() == 1);
        const App::ConfigOptionValue& option = fff_params.config_options.front();
        const tl::expected<std::optional<Domain::ConfigItem>, std::string> converted =
            (*option.convert)(Domain::PrinterTechnology::SLA, split_arguments(option), false);
        REQUIRE(converted.has_value());
        CHECK_FALSE(converted->has_value());
    }
}

TEST_CASE("CLI reads an empty value of a list option as an empty list", "[cli]")
{
    // As in PrusaSlicer 2.x: an empty value is no G-code substitutions, not a list of one empty
    // value.
    {
        const App::InitParams params = read_export_cli({"--gcode-substitutions", ""});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(convert_only_option(params, Domain::PrinterTechnology::FFF)
                  .get<std::vector<std::string>>()
                  .empty());
    }

    // A value is still read as it is.
    const App::InitParams params = read_export_cli({"--gcode-substitutions", "a"});
    REQUIRE_FALSE(params.exit_code.has_value());
    CHECK(
        convert_only_option(params, Domain::PrinterTechnology::FFF).get<std::vector<std::string>>()
        == std::vector<std::string>{"a"}
    );

    // The occurrences of the option are joined, an empty one adds no item.
    const std::vector<std::string> printers{"Prusa MK3 0.4"};
    const auto converted = [&printers](const std::vector<std::string>& args)
    {
        INFO(CLI::detail::join(args, " "));
        const auto items = convert_options(args, printers);
        INFO((items.has_value() ? std::string{} : items.error()));
        REQUIRE(items.has_value());
        REQUIRE(items->size() == 1);
        return items->front().get<std::vector<std::string>>();
    };
    CHECK(
        converted(
            {"--gcode-substitutions", "", "--gcode-substitutions", "M107,M107 ; replaced,i,n"}
        )
        == std::vector<std::string>{"M107", "M107 ; replaced", "i", "n"}
    );
    CHECK(
        converted(
            {"--gcode-substitutions", "M107,M107 ; replaced,i,n", "--gcode-substitutions", ""}
        )
        == std::vector<std::string>{"M107", "M107 ; replaced", "i", "n"}
    );
    CHECK(converted({"--gcode-substitutions", "", "--gcode-substitutions", ""}).empty());

    // A missing value is still an error of the command line.
    CHECK(read_export_cli({"--gcode-substitutions"}).exit_code.has_value());
}

TEST_CASE("CLI reads a list in brackets also after a printer name", "[cli]")
{
    const std::vector<std::string> printers{"Prusa MK4 0.4", "XL"};
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{"--machine-max-acceleration-extruding", "[1000,1200]"},
          std::vector<std::string>{"--machine-max-acceleration-extruding=[1000,1200]"},
          std::vector<
              std::string>{"--machine-max-acceleration-extruding", "Prusa MK4 0.4:[1000,1200]"},
          std::vector<
              std::string>{"--machine-max-acceleration-extruding=Prusa MK4 0.4:[1000,1200]"},
          std::vector<std::string>{"--machine-max-acceleration-extruding", ":[1000,1200]"},
          std::vector<std::string>{"--machine-max-acceleration-extruding=:[1000,1200]"}})
    {
        INFO(args.back());
        const auto converted = convert_options(args, printers);
        INFO((converted.has_value() ? std::string{} : converted.error()));
        REQUIRE(converted.has_value());
        REQUIRE(converted->size() == 1);
        CHECK(converted->front().get<std::vector<double>>() == std::vector<double>{1000., 1200.});
    }

    // The items of a list in brackets after a printer name are split at the commas only, as
    // without a printer name.
    const auto several = convert_options(
        {"--machine-max-acceleration-extruding", "XL:[1000,1200]", "1500"},
        printers
    );
    REQUIRE(several.has_value());
    REQUIRE(several->size() == 1);
    CHECK(several->front().get<std::vector<double>>() == std::vector<double>{1000., 1200., 1500.});
}

TEST_CASE("CLI reads no printer name in a list in brackets", "[cli]")
{
    const std::vector<std::string> items{"Prusa MK3 0.4: ready", "ready", "i", "rename"};
    const std::vector<std::vector<std::string>> command_lines{
        {"--gcode-substitutions", "[Prusa MK3 0.4: ready,ready,i,rename]"},
        {"--gcode-substitutions=[Prusa MK3 0.4: ready,ready,i,rename]"}
    };
    const auto read = [](const std::vector<std::string>& args)
    {
        App::InitParams params = read_export_cli(args);
        REQUIRE_FALSE(params.exit_code.has_value());
        REQUIRE(params.config_options.size() == 1);
        CHECK(params.config_options.front().starts_with_list);
        return params;
    };

    SECTION("A project of one printer")
    {
        for (const std::vector<std::string>& args : command_lines) {
            INFO(args.back());
            const App::InitParams params = read(args);
            const tl::expected<App::AssignedConfigOptions, std::string> assigned =
                App::assign_config_options(params.config_options, {"Prusa MK3 0.4"}, {0}, 0);
            REQUIRE(assigned.has_value());
            REQUIRE(assigned->printers.size() == 1);
            REQUIRE(assigned->printers.front().options.size() == 1);
            const App::AssignedConfigOption& option = assigned->printers.front().options.front();
            CHECK_FALSE(option.named_printer);
            const tl::expected<std::optional<Domain::ConfigItem>, std::string> converted =
                (*option.option->convert)(Domain::PrinterTechnology::FFF, option.arguments, false);
            REQUIRE(converted.has_value());
            REQUIRE(converted->has_value());
            CHECK(converted->value().get<std::vector<std::string>>() == items);
        }
    }

    SECTION("A project whose objects are on several printers")
    {
        for (const std::vector<std::string>& args : command_lines) {
            INFO(args.back());
            const App::InitParams params = read(args);
            const tl::expected<App::AssignedConfigOptions, std::string> assigned =
                App::assign_config_options(
                    params.config_options,
                    {"Prusa MK3 0.4", "Prusa MK3.9S 0.4 HF"},
                    {0, 1},
                    0
                );
            REQUIRE_FALSE(assigned.has_value());
            CHECK(assigned.error().find("several printers") != std::string::npos);
        }
    }
}

TEST_CASE("CLI reads the configuration values as a whole for an action without printers", "[cli]")
{
    const App::InitParams query =
        read_cli({"--query-printer-models", "--gcode-flavor", "typo:klipper"});
    REQUIRE(query.exit_code.has_value());
    CHECK(*query.exit_code == static_cast<int>(CLI::ExitCodes::ValidationError));
    CHECK(query.config_options.empty());

    for (const std::vector<std::string>& args :
         {std::vector<
              std::string>{"--query-print-tool-filament-profiles", "--layer-height", "MK4:0.2"},
          std::vector<std::string>{"--help-fff", "--layer-height", "MK4:0.2"},
          std::vector<std::string>{"--layer-height", "MK4:0.2"}})
    {
        INFO(args.front());
        const App::InitParams params = read_cli(args);
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code == static_cast<int>(CLI::ExitCodes::ConversionError));
        CHECK(params.config_options.empty());
    }

    // The same values for an action loading the print data, whose printers they may name.
    CHECK_FALSE(read_export_cli({"--gcode-flavor", "typo:klipper"}).exit_code.has_value());
    CHECK_FALSE(read_export_cli({"--layer-height", "MK4:0.2"}).exit_code.has_value());
}

TEST_CASE("CLI names the option of a value with too many items", "[cli]")
{
    std::ostringstream errors;
    std::streambuf* const cerr_buffer = std::cerr.rdbuf(errors.rdbuf());
    const App::InitParams params      = read_cli({"--layer-height", "0.2,0.3"});
    std::cerr.rdbuf(cerr_buffer);
    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code == static_cast<int>(CLI::ExitCodes::ArgumentMismatch));
    INFO(errors.str());
    CHECK(
        errors.str().find("--layer-height: At Most 1 required but received 2") != std::string::npos
    );
}

TEST_CASE(
    "CLI reads the occurrences of an option as one value for an action without printers",
    "[cli]"
)
{
    std::ostringstream errors;
    std::streambuf* const cerr_buffer = std::cerr.rdbuf(errors.rdbuf());
    const App::InitParams params =
        read_cli({"--query-printer-models", "--layer-height", "0.2", "--layer-height", "0.3"});
    std::cerr.rdbuf(cerr_buffer);
    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code == static_cast<int>(CLI::ExitCodes::ArgumentMismatch));
    CHECK(params.config_options.empty());
    INFO(errors.str());
    CHECK(
        errors.str().find("--layer-height: At Most 1 required but received 2") != std::string::npos
    );

    // The items of a list given several times are joined, as before.
    CHECK_FALSE(
        read_cli(
            {"--query-printer-models",
             "--machine-max-acceleration-extruding",
             "1000",
             "--machine-max-acceleration-extruding",
             "[1200,1500]"}
        )
            .exit_code.has_value()
    );
    // A value given once per printer for an action loading the print data.
    CHECK_FALSE(
        read_export_cli({"--layer-height", "0.2", "--layer-height", "MK4:0.3"})
            .exit_code.has_value()
    );
}

TEST_CASE("CLI shows the help whatever the configuration values are", "[cli]")
{
    CHECK(read_cli({"--layer-height", "bad", "--help"}).exit_code == EXIT_SUCCESS);
    CHECK(read_cli({"--help", "--layer-height", "MK4:bad"}).exit_code == EXIT_SUCCESS);

    const App::InitParams params = read_cli({"--layer-height", "bad"});
    REQUIRE(params.exit_code.has_value());
    CHECK(*params.exit_code != EXIT_SUCCESS);
}

TEST_CASE("CLI converts a value naming a printer for that printer", "[cli]")
{
    const std::vector<std::string> printers{"MK4", "XL"};

    const auto converted = convert_options({"--layer-height", "XL:0.3"}, printers);
    REQUIRE(converted.has_value());
    REQUIRE(converted->size() == 1);
    CHECK(converted->front().get<double>() == 0.3);

    const auto enum_value = convert_options({"--support-material", "XL:none"}, printers);
    REQUIRE(enum_value.has_value());
    REQUIRE(enum_value->size() == 1);
    CHECK(enum_value->front().get<Domain::SupportMode>() == Domain::SupportMode::None);

    const auto list =
        convert_options({"--machine-max-acceleration-extruding", "XL:1000,1200"}, printers);
    REQUIRE(list.has_value());
    REQUIRE(list->size() == 1);
    CHECK(list->front().get<std::vector<double>>() == std::vector<double>{1000., 1200.});

    // Values without a printer name of a list are joined as the command line joined them.
    const auto joined = convert_options(
        {"--machine-max-acceleration-extruding",
         "1000",
         "--machine-max-acceleration-extruding",
         "1200,1500"},
        printers
    );
    REQUIRE(joined.has_value());
    REQUIRE(joined->size() == 1);
    CHECK(joined->front().get<std::vector<double>>() == std::vector<double>{1000., 1200., 1500.});
}

TEST_CASE("CLI sets and clears a flag without a printer name", "[cli]")
{
    const std::vector<std::string> printers{"MK4"};
    const auto flag = [&printers](const std::vector<std::string>& args)
    {
        const auto converted = convert_options(args, printers);
        INFO((converted.has_value() ? std::string{} : converted.error()));
        REQUIRE(converted.has_value());
        REQUIRE(converted->size() == 1);
        return converted->front().get<bool>();
    };

    CHECK(flag({"--gcode-comments"}));
    CHECK(flag({"--gcode-comments=true"}));
    CHECK(flag({"--gcode-comments=1"}));
    CHECK(flag({"--gcode-comments", "--gcode-comments"}));
    CHECK_FALSE(flag({"--no-gcode-comments"}));
    CHECK_FALSE(flag({"--gcode-comments=false"}));
    CHECK_FALSE(flag({"--gcode-comments=0"}));
    // A value starting with a colon names no printer.
    CHECK_FALSE(flag({"--gcode-comments=:false"}));
    // The last occurrence counts.
    CHECK(flag({"--no-gcode-comments", "--gcode-comments"}));
    CHECK_FALSE(flag({"--gcode-comments", "--no-gcode-comments"}));
    CHECK_FALSE(flag({"--gcode-comments=true", "--gcode-comments=false"}));
    CHECK(flag({"--gcode-comments=false", "--gcode-comments=1"}));
}

TEST_CASE("CLI names a flag given an invalid value", "[cli]")
{
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{"--gcode-comments=MK4"},
          std::vector<std::string>{"--gcode-comments=yes"},
          std::vector<std::string>{"--gcode-comments=2"},
          std::vector<std::string>{"--gcode-comments=MK4:maybe"},
          std::vector<std::string>{"--gcode-comments=MK4:no"},
          std::vector<std::string>{"--gcode-comments=MK4:"},
          std::vector<std::string>{"--gcode-comments", "--gcode-comments=off"},
          std::vector<std::string>{"--gcode-comments="},
          std::vector<std::string>{"--gcode-comments={}"},
          std::vector<std::string>{"--no-gcode-comments=false"},
          std::vector<std::string>{"--no-gcode-comments=true"},
          std::vector<std::string>{"--no-gcode-comments="},
          std::vector<std::string>{"--no-gcode-comments={}"},
          std::vector<std::string>{"--no-gcode-comments=MK4:true"},
          // A flag that is not the last argument.
          std::vector<std::string>{"--gcode-comments=", "model.stl"},
          std::vector<std::string>{"--no-gcode-comments=true", "--layer-height", "0.2"},
          // "--" ends the arguments of a list option, the flag is read as a flag.
          std::vector<std::string>{
              "--machine-max-acceleration-extruding",
              "1000",
              "--",
              "--gcode-comments="
          },
          std::vector<std::string>{
              "--machine-max-acceleration-extruding",
              "1000",
              "--",
              "--no-gcode-comments=1"
          }})
    {
        for (const bool loads_print_data : {true, false}) {
            INFO(args.back() << (loads_print_data ? " exporting" : " querying"));
            std::vector<std::string> command_line = args;
            if (!loads_print_data) {
                command_line.insert(command_line.begin(), "--query-printer-models");
            }
            std::ostringstream errors;
            std::streambuf* const cerr_buffer = std::cerr.rdbuf(errors.rdbuf());
            const App::InitParams params =
                loads_print_data ? read_export_cli(command_line) : read_cli(command_line);
            std::cerr.rdbuf(cerr_buffer);
            INFO(errors.str());
            REQUIRE(params.exit_code.has_value());
            CHECK(*params.exit_code != EXIT_SUCCESS);
            CHECK(params.config_options.empty());
            CHECK(errors.str().find("gcode-comments") != std::string::npos);
        }
    }
}

TEST_CASE("CLI checks the values of flags given as Windows style options", "[cli]")
{
    // CLI11 reads "/<option>:<value>" on Windows.
    const auto read = [](std::vector<std::string> arguments)
    {
        arguments.insert(arguments.begin(), {"prusa-slicer", "--export-gcode"});
        std::vector<char*> argv;
        for (std::string& argument : arguments) {
            argv.push_back(argument.data());
        }
        CLI::App app;
        app.allow_windows_style_options();
        std::ostringstream errors;
        std::streambuf* const cerr_buffer = std::cerr.rdbuf(errors.rdbuf());
        App::InitParams params =
            App::Launcher::read_cli(app, "test", static_cast<int>(argv.size()), argv.data());
        std::cerr.rdbuf(cerr_buffer);
        return std::pair{std::move(params), errors.str()};
    };

    for (const std::string& argument :
         {"/no-gcode-comments:1", "/no-gcode-comments:", "/gcode-comments:", "/gcode-comments:{}"})
    {
        INFO(argument);
        const auto [params, errors] = read({argument});
        INFO(errors);
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code != EXIT_SUCCESS);
        CHECK(errors.find("gcode-comments") != std::string::npos);
    }

    const auto [params, errors] = read({"/gcode-comments:false"});
    REQUIRE_FALSE(params.exit_code.has_value());
    REQUIRE(params.config_options.size() == 1);
    CHECK(params.config_options.front().arguments == std::vector<std::string>{"false"});
}

TEST_CASE("CLI reads an argument looking like a flag as the value of an option", "[cli]")
{
    for (const std::string& output :
         {"--no-gcode-comments=true.gcode", "--gcode-comments=", "--gcode-comments={}"})
    {
        INFO(output);
        const App::InitParams params = read_export_cli({"-o", output, "model.stl"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.output == output);
        CHECK(params.config_options.empty());
        CHECK(params.input.input_files == std::vector<std::string>{"model.stl"});
    }
}

TEST_CASE("CLI shows the help whatever the values of the flags are", "[cli]")
{
    CHECK(read_cli({"--no-gcode-comments=false", "--help"}).exit_code == EXIT_SUCCESS);
    CHECK(read_cli({"--help", "--gcode-comments="}).exit_code == EXIT_SUCCESS);
    CHECK(read_cli({"--help", "--gcode-comments=maybe"}).exit_code == EXIT_SUCCESS);
}

TEST_CASE("--help-fff shows the negation of a flag beside the flag", "[cli]")
{
    std::ostringstream help;
    std::streambuf* const cerr_buffer = std::cerr.rdbuf(help.rdbuf());
    const App::InitParams params      = read_cli({"--help-fff"});
    std::cerr.rdbuf(cerr_buffer);
    CHECK(params.exit_code == EXIT_SUCCESS);
    CHECK(help.str().find("--gcode-comments, --no-gcode-comments") != std::string::npos);
    // The negation is not listed on its own.
    CHECK(help.str().find("  --no-gcode-comments") == std::string::npos);
}

TEST_CASE("CLI reads a flag naming a printer as a boolean value", "[cli]")
{
    const std::vector<std::string> printers{"MK4", "XL"};
    const auto flag = [&printers](const std::vector<std::string>& args)
    {
        const auto converted = convert_options(args, printers);
        INFO((converted.has_value() ? std::string{} : converted.error()));
        REQUIRE(converted.has_value());
        REQUIRE(converted->size() == 1);
        return converted->front().get<bool>();
    };

    CHECK(flag({"--gcode-comments=MK4:true"}));
    CHECK(flag({"--gcode-comments=XL:1"}));
    CHECK_FALSE(flag({"--gcode-comments=MK4:false"}));
    CHECK_FALSE(flag({"--gcode-comments=MK4:0"}));

    // Read as a value without a printer name, which is not a boolean value.
    const auto error = convert_options({"--gcode-comments=Mini:true"}, printers);
    REQUIRE_FALSE(error.has_value());
    CHECK(error.error().find("--gcode-comments") != std::string::npos);

    const auto twice = convert_options({"--gcode-comments", "--gcode-comments=MK4:true"}, printers);
    REQUIRE_FALSE(twice.has_value());
    CHECK(twice.error().find("given more than once") != std::string::npos);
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

    SECTION("A list option takes one argument, the following arguments are input files")
    {
        const InitParams params = read_arguments(
            {"--printer-profile",
             "Original Prusa MK4",
             "--material-profile",
             "MK4:Prusament PLA,Prusament PETG",
             "--tool-print-profile",
             "T0",
             "project.3mf",
             "--material-profile",
             "Generic PLA",
             "model.stl"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.input.material_profile_presets
            == Values{"MK4:Prusament PLA,Prusament PETG", "Generic PLA"}
        );
        CHECK(params.input.tool_profile_presets == Values{"T0"});
        CHECK(params.input.input_files == Values{"project.3mf", "model.stl"});
    }

    SECTION("An empty list in brackets takes no further argument")
    {
        const InitParams params = read_arguments(
            {"--material-profile", "[]", "--tool-print-profile=[]", "model.stl", "--export-gcode"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.input.material_profile_presets == Values{""});
        CHECK(params.input.tool_profile_presets == Values{""});
        CHECK(params.input.input_files == Values{"model.stl"});
        CHECK(params.action.export_gcode);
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
             "--print-profile=0.20 Shop,",
             "--printer-profile=Shop MK4,",
             "project.3mf"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(printer_profiles(params) == Values{"[A,B]", "Shop MK4,"});
        CHECK(print_profiles(params) == Values{"[Draft]", "MK4:[Draft]", "0.20 Shop,"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }

    SECTION("A bracketed list is expanded as before")
    {
        const InitParams params = read_arguments(
            {"project.3mf",
             "--material-profile",
             "[Prusament PLA, Prusament PETG,]",
             "--material-profile",
             "[PLA,[PETG,[]],ASA]",
             "--tool-print-profile",
             "[Draft]",
             "--tool-print-profile",
             ","}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(
            params.input.material_profile_presets
            == Values{"Prusament PLA,Prusament PETG", "PLA,PETG,ASA"}
        );
        CHECK(params.input.tool_profile_presets == Values{"Draft", ","});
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
             "%%",
             "--material-profile",
             "MK4:%%"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(print_profiles(params) == Values{"{}"});
        CHECK(printer_profiles(params) == Values{"%%"});
        CHECK(params.input.tool_profile_presets == Values{"{}"});
        CHECK(params.input.material_profile_presets == Values{"%%", "MK4:%%"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }

    SECTION("\"{}\" and \"%%\" in a bracketed list")
    {
        const InitParams params =
            read_arguments({"project.3mf", "--material-profile=PLA", "--material-profile=[{},%%]"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.input.material_profile_presets == Values{"PLA", "{},%%"});
        CHECK(params.input.input_files == Values{"project.3mf"});
    }
}

TEST_CASE("--help tells what --save writes", "[cli]")
{
    std::string program = "prusa-slicer";
    std::vector<char*> argv{program.data()};
    CLI::App app;
    App::Launcher::read_cli(app, "test", static_cast<int>(argv.size()), argv.data());
    // The help is wrapped, so a phrase may span lines: compare with single spaces.
    std::string help = app.help();
    std::replace(help.begin(), help.end(), '\n', ' ');
    help.erase(
        std::unique(
            help.begin(),
            help.end(),
            [](const char a, const char b) { return a == ' ' && b == ' '; }
        ),
        help.end()
    );
    CHECK(help.find("--save FILE") != std::string::npos);
    CHECK(help.find("configuration file of PrusaSlicer 3.0 in JSON") != std::string::npos);
    CHECK(help.find("File > Export > Export Config") != std::string::npos);
    CHECK(help.find("PrusaSlicer 3.0 loads it with --load") != std::string::npos);
    CHECK(help.find("PrusaSlicer 2.x cannot load it") != std::string::npos);
    CHECK(help.find("the virtual extruders") != std::string::npos);
    CHECK(help.find("--output, when given, is written instead of FILE") != std::string::npos);
}

TEST_CASE("--output is written instead of the FILE of --save", "[cli]")
{
    SECTION("--save alone")
    {
        const InitParams params = read_arguments({"--save", "saved.json"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.action.configuration_save);
        CHECK(params.misc.output == std::optional<std::string>{"saved.json"});
    }
    SECTION("--output after --save")
    {
        const InitParams params = read_arguments({"--save", "saved.json", "--output", "out.json"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.output == std::optional<std::string>{"out.json"});
    }
    SECTION("--output before --save")
    {
        const InitParams params = read_arguments({"--output", "out.json", "--save", "saved.json"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.output == std::optional<std::string>{"out.json"});
    }
}

TEST_CASE("CLI reads a list of post-processors one entry per occurrence", "[cli]")
{
    using Values = std::vector<std::string>;
    const std::string json_entry{
        R"({"plugin":"org.example.a","version":"1.0.0","enabled":true,"params":{"x":1,"y":"a,b"}})"
    };
    const std::vector<std::string> printers{"Prusa MK3 0.4"};

    SECTION("A JSON entry is not split at its commas, the short form is taken as it is")
    {
        const std::vector<std::string> args{
            "--print-post-processors",
            json_entry,
            "--print-post-processors",
            "org.example.b@2.0.0",
            "--printer-post-processors",
            "org.example.c",
            "model.stl"
        };
        const InitParams params = read_export_cli(args);
        REQUIRE_FALSE(params.exit_code.has_value());
        // The following argument is an input file.
        CHECK(params.input.input_files == Values{"model.stl"});

        const auto items = convert_options(args, printers);
        INFO((items.has_value() ? std::string{} : items.error()));
        REQUIRE(items.has_value());
        REQUIRE(items->size() == 2);
        CHECK(items->at(0).name() == "print_post_processors");
        CHECK(items->at(0).get<Values>() == Values{json_entry, "org.example.b@2.0.0"});
        CHECK(items->at(1).name() == "printer_post_processors");
        CHECK(items->at(1).get<Values>() == Values{"org.example.c"});
    }

    SECTION("An empty value gives an empty list")
    {
        const auto items = convert_options({"--print-post-processors", ""}, printers);
        REQUIRE(items.has_value());
        REQUIRE(items->size() == 1);
        CHECK(items->front().get<Values>().empty());
    }

    SECTION("An invalid JSON entry fails the bed at slicing, not the command line")
    {
        const InitParams params = read_export_cli({"--print-post-processors", R"({"plugin":)"});
        CHECK_FALSE(params.exit_code.has_value());
    }

    SECTION("A short form that cannot be read is an error of the command line")
    {
        using Catch::Generators::as;
        const std::string entry =
            GENERATE(as<std::string>{}, "marker", "org.example.a@", "org.example.a@1.x", "a b.c");
        INFO(entry);
        const InitParams params = read_export_cli({"--print-post-processors", entry});
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code != EXIT_SUCCESS);
    }
}

namespace {

/**
 * @brief Unique temporary directory with an empty file, removed at the end of the scope.
 */
class TempDirWithFile final
{
public:
    TempDirWithFile() :
        m_path(
            boost::filesystem::temp_directory_path()
            / boost::filesystem::unique_path("slic3r-read-cli-tests-%%%%-%%%%")
        )
    {
        boost::filesystem::create_directories(m_path);
        std::ofstream{file().string()}.close();
    }

    ~TempDirWithFile()
    {
        boost::system::error_code ec;
        boost::filesystem::remove_all(m_path, ec);
    }

    TempDirWithFile(const TempDirWithFile&)            = delete;
    TempDirWithFile& operator=(const TempDirWithFile&) = delete;

    const boost::filesystem::path& path() const
    {
        return m_path;
    }

    boost::filesystem::path file() const
    {
        return m_path / "job.gcode";
    }

private:
    boost::filesystem::path m_path;
};

} // namespace

TEST_CASE("CLI reads --plugin-dir and the limits of the post-processors", "[cli]")
{
    using Values = std::vector<std::string>;
    const TempDirWithFile temp_dir;
    const std::string dir{temp_dir.path().string()};

    SECTION("--plugin-dir takes one existing directory per occurrence")
    {
        const InitParams params =
            read_export_cli({"--plugin-dir", dir, "--plugin-dir", dir, "model.stl"});
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.plugin_dirs == Values{dir, dir});
        CHECK(params.input.input_files == Values{"model.stl"});
    }

    SECTION("--plugin-dir must be an existing directory")
    {
        const std::string missing{(temp_dir.path() / "missing").string()};
        const std::string not_dir{temp_dir.file().string()};
        CHECK(read_export_cli({"--plugin-dir", missing}).exit_code.has_value());
        CHECK(read_export_cli({"--plugin-dir", not_dir}).exit_code.has_value());
    }

    SECTION("The limits")
    {
        const InitParams params = read_export_cli(
            {"--post-process-timeout",
             "0",
             "--post-process-export-timeout",
             "-1",
             "--post-process-memory-limit",
             "2048",
             "--post-process-output-limit",
             "16"}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        CHECK(params.misc.post_process_timeout == 0);
        CHECK(params.misc.post_process_export_timeout == -1);
        CHECK(params.misc.post_process_memory_limit == 2048);
        CHECK(params.misc.post_process_output_limit == 16);

        const InitParams defaults = read_export_cli({});
        CHECK_FALSE(defaults.misc.post_process_timeout.has_value());
        CHECK_FALSE(defaults.misc.post_process_output_limit.has_value());
    }

    SECTION("A limit is a whole number of at least -1")
    {
        using Catch::Generators::as;
        const std::string value = GENERATE(as<std::string>{}, "-2", "1.5", "ten", "");
        INFO(value);
        CHECK(read_export_cli({"--post-process-timeout", value}).exit_code.has_value());
    }
}

TEST_CASE("CLI reads plugin post-process", "[cli]")
{
    using Params = std::vector<std::pair<std::string, std::string>>;
    const TempDirWithFile temp_dir;
    const std::string input{temp_dir.file().string()};
    const std::string dir{temp_dir.path().string()};

    SECTION("Valid arguments")
    {
        const InitParams params = read_cli(
            {"plugin",
             "post-process",
             "--plugin",
             "org.example.a.marker",
             "--param",
             "text=a=b",
             "--param",
             "empty=",
             "--plugin-dir",
             dir,
             "--post-process-timeout",
             "5",
             "-o",
             "out.gcode",
             input}
        );
        REQUIRE_FALSE(params.exit_code.has_value());
        const auto* action =
            std::get_if<App::PluginPostProcessActionParams>(&params.action.subcommand_action);
        REQUIRE(action != nullptr);
        CHECK(action->plugin == "org.example.a.marker");
        CHECK(action->params == Params{{"text", "a=b"}, {"empty", ""}});
        CHECK(action->input_path == input);
        CHECK(action->output_path == "out.gcode");
        CHECK(params.misc.plugin_dirs == std::vector<std::string>{dir});
        CHECK(params.misc.post_process_timeout == 5);
    }

    SECTION("Invalid arguments")
    {
        const std::vector<std::string> args = GENERATE_COPY(
            // A parameter without a name or a value.
            std::vector<std::string>{"--param", "text", "-o", "out.gcode", input},
            std::vector<std::string>{"--param", "=x", "-o", "out.gcode", input},
            // No output.
            std::vector<std::string>{input},
            // A missing input.
            std::vector<std::string>{"-o", "out.gcode", dir + "/missing.gcode"}
        );
        std::vector<std::string> command{"plugin", "post-process", "--plugin", "org.example.a.b"};
        command.insert(command.end(), args.begin(), args.end());
        INFO(CLI::detail::join(command, " "));
        const InitParams params = read_cli(command);
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code != EXIT_SUCCESS);
    }

    SECTION("The plugin is required")
    {
        const InitParams params = read_cli({"plugin", "post-process", "-o", "out.gcode", input});
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code != EXIT_SUCCESS);
    }
}

TEST_CASE("CLI reads the plugin type of plugin init", "[cli]")
{
    SECTION("A project plugin by default")
    {
        const InitParams params = read_cli({"plugin", "init"});
        REQUIRE_FALSE(params.exit_code.has_value());
        const auto* action =
            std::get_if<App::PluginInitActionParams>(&params.action.subcommand_action);
        REQUIRE(action != nullptr);
        CHECK(action->type == "project.plugin");
    }

    SECTION("A G-code post-processor")
    {
        const InitParams params = read_cli({"plugin", "init", "--type", "gcode.post_processor"});
        REQUIRE_FALSE(params.exit_code.has_value());
        const auto* action =
            std::get_if<App::PluginInitActionParams>(&params.action.subcommand_action);
        REQUIRE(action != nullptr);
        CHECK(action->type == "gcode.post_processor");
    }

    SECTION("An unknown type")
    {
        const InitParams params = read_cli({"plugin", "init", "-t", "gcode.filter"});
        REQUIRE(params.exit_code.has_value());
        CHECK(*params.exit_code != EXIT_SUCCESS);
    }
}
