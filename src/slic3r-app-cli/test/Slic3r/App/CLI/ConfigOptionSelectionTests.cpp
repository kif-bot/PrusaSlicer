#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/CLI/ConfigOptionSelection.hpp"
#include "Slic3r/App/Init.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using Slic3r::App::AssignedConfigOptions;
using Slic3r::App::ConfigOptionValue;

namespace {

using Arguments = std::vector<std::string>;

/**
 * @brief Returns an occurrence of @p option with the arguments @p arguments.
 */
ConfigOptionValue
make_option(const std::string& option, const Arguments& arguments, const bool joins_values = false)
{
    ConfigOptionValue result;
    result.option            = option;
    result.key               = option.substr(2);
    result.arguments         = arguments;
    result.joins_values      = joins_values;
    result.job_wide          = option == "--output-filename-format";
    return result;
}

/**
 * @brief Assigns @p options, which has to succeed.
 */
AssignedConfigOptions assign(
    const std::vector<ConfigOptionValue>& options,
    const std::vector<std::string>& printers,
    const std::vector<std::size_t>& printers_holding_objects = {},
    const std::size_t selected_printer                       = 0
)
{
    const tl::expected<AssignedConfigOptions, std::string> result = Slic3r::App::
        assign_config_options(options, printers, printers_holding_objects, selected_printer);
    INFO((result.has_value() ? std::string{} : result.error()));
    REQUIRE(result.has_value());
    return result.value();
}

/**
 * @brief Returns the error of assigning @p options, which has to fail.
 */
std::string assign_error(
    const std::vector<ConfigOptionValue>& options,
    const std::vector<std::string>& printers,
    const std::vector<std::size_t>& printers_holding_objects = {}
)
{
    const tl::expected<AssignedConfigOptions, std::string> result =
        Slic3r::App::assign_config_options(options, printers, printers_holding_objects, 0);
    REQUIRE_FALSE(result.has_value());
    return result.error();
}

} // namespace

TEST_CASE("A configuration value may start with the name of a printer", "[cli]")
{
    const std::vector<std::string> printers{"MK4", "XL", "Foo, Bar"};

    SECTION("The value is for the printer it names")
    {
        const AssignedConfigOptions result = assign(
            {make_option("--layer-height", {"XL:0.2"}),
             make_option("--layer-height", {" MK4 :0.3"}),
             make_option("--layer-height", {"Foo_ Bar:0.1"})},
            printers
        );
        REQUIRE(result.printers.size() == 3);
        CHECK(result.printers[0].printer_index == 0);
        CHECK(result.printers[0].printer_name == "MK4");
        CHECK(result.printers[0].options.at(0).arguments == Arguments{"0.3"});
        CHECK(result.printers[0].options.at(0).named_printer);
        CHECK(result.printers[1].printer_index == 1);
        CHECK(result.printers[1].options.at(0).arguments == Arguments{"0.2"});
        CHECK(result.printers[2].printer_index == 2);
        CHECK(result.printers[2].options.at(0).arguments == Arguments{"0.1"});
    }

    SECTION("The printer name ends at the first colon")
    {
        const AssignedConfigOptions result =
            assign({make_option("--start-gcode", {"XL:M117 MK4: ready"})}, printers);
        REQUIRE(result.printers.size() == 1);
        CHECK(result.printers[0].printer_index == 1);
        CHECK(result.printers[0].options.at(0).arguments == Arguments{"M117 MK4: ready"});
    }

    SECTION("The printer name starts the first argument")
    {
        const AssignedConfigOptions result = assign(
            {make_option("--temperatures", {"XL:200", "210"}, true),
             make_option("--temperatures", {"Foo, Bar:220", "230"}, true),
             make_option("--start-gcode", {"G28", "MK4:G1"})},
            printers
        );
        REQUIRE(result.printers.size() == 3);
        CHECK(result.printers[0].printer_index == 0);
        CHECK(result.printers[0].options.at(0).arguments == Arguments{"G28", "MK4:G1"});
        CHECK_FALSE(result.printers[0].options.at(0).named_printer);
        CHECK(result.printers[1].printer_index == 1);
        CHECK(result.printers[1].options.at(0).arguments == Arguments{"200", "210"});
        CHECK(result.printers[2].printer_index == 2);
        CHECK(result.printers[2].options.at(0).arguments == Arguments{"220", "230"});
    }

    SECTION("A list in brackets names no printer")
    {
        ConfigOptionValue option =
            make_option("--gcode-substitutions", {"XL: ready", "ready", "i", "rename"}, true);
        option.starts_with_list            = true;
        const AssignedConfigOptions result = assign({option}, printers);
        REQUIRE(result.printers.size() == 1);
        CHECK(result.printers[0].printer_index == 0);
        CHECK(
            result.printers[0].options.at(0).arguments
            == Arguments{"XL: ready", "ready", "i", "rename"}
        );
        CHECK_FALSE(result.printers[0].options.at(0).named_printer);
        CHECK(
            assign_error({option}, printers, {0, 1}).find("several printers") != std::string::npos
        );
    }

    SECTION("A leading colon names no printer, the value follows it")
    {
        const AssignedConfigOptions result = assign(
            {make_option("--start-gcode", {":MK4: ready"}), make_option("--end-gcode", {"::done"})},
            printers
        );
        REQUIRE(result.printers.size() == 1);
        CHECK(result.printers[0].printer_index == 0);
        CHECK(result.printers[0].options.at(0).arguments == Arguments{"MK4: ready"});
        CHECK_FALSE(result.printers[0].options.at(0).named_printer);
        CHECK(result.printers[0].options.at(1).arguments == Arguments{":done"});
    }

    SECTION("The arguments are split after the printer name is removed")
    {
        // Splits as a list in brackets, the first argument only when it was read.
        const auto split = std::make_shared<const Slic3r::App::ConfigOptionSplit>(
            [](const Arguments& arguments, const bool first_argument_read)
            {
                Arguments result;
                for (std::size_t index = 0; index < arguments.size(); ++index) {
                    const std::string& argument = arguments[index];
                    if (index == 0 && first_argument_read && argument == "[1000,1200]") {
                        result.insert(result.end(), {"1000", "1200"});
                    } else {
                        result.push_back(
                            (index == 0 && first_argument_read ? "read " : "") + argument
                        );
                    }
                }
                return result;
            }
        );
        std::vector<ConfigOptionValue> options{
            make_option("--accelerations", {"XL:[1000,1200]"}, true),
            make_option("--accelerations", {":[1000,1200]"}, true),
            make_option("--layer-height", {"MK4:0.2", "x"}),
            make_option("--first-layer-height", {"0.2"}),
        };
        for (ConfigOptionValue& option : options) {
            option.split = split;
        }
        const AssignedConfigOptions result = assign(options, printers);
        REQUIRE(result.printers.size() == 2);
        const std::vector<Slic3r::App::AssignedConfigOption>& first = result.printers[0].options;
        REQUIRE(first.size() == 3);
        CHECK(first[0].arguments == Arguments{"1000", "1200"});
        CHECK(first[1].arguments == Arguments{"read 0.2", "x"});
        CHECK(first[2].arguments == Arguments{"0.2"});
        REQUIRE(result.printers[1].options.size() == 1);
        CHECK(result.printers[1].options[0].arguments == Arguments{"1000", "1200"});
    }

    SECTION("An error names the option and its value")
    {
        const std::string error = assign_error(
            {make_option("--layer-height", {"Bench/XL:0.2"})},
            {"Bench/XL", "Bench/XL"}
        );
        CHECK(error.starts_with("--layer-height \"Bench/XL:0.2\": "));
    }
}

TEST_CASE(
    "A configuration value without a printer name is for the printer holding objects",
    "[cli]"
)
{
    const std::vector<std::string> printers{"MK4", "XL"};
    const std::vector<ConfigOptionValue> options{make_option("--layer-height", {"0.2"})};

    SECTION("The only printer holding objects")
    {
        const AssignedConfigOptions result = assign(options, printers, {1});
        REQUIRE(result.printers.size() == 1);
        CHECK(result.printers[0].printer_index == 1);
    }

    SECTION("The selected printer when no printer holds objects")
    {
        const AssignedConfigOptions result = assign(options, printers, {}, 1);
        REQUIRE(result.printers.size() == 1);
        CHECK(result.printers[0].printer_index == 1);
    }

    SECTION("An error when several printers hold objects")
    {
        const std::string error = assign_error(
            {make_option("--layer-height", {"MK4:0.3"}), make_option("--start-gcode", {":G28"})},
            printers,
            {0, 1}
        );
        CHECK(error.starts_with("--start-gcode \":G28\": "));
        CHECK(error.find("several printers (MK4, XL)") != std::string::npos);
        // The example is right for flags too, which take their value after "=".
        CHECK(error.find("--start-gcode=\"MK4:G28\"") != std::string::npos);
    }

    SECTION("Without printers the values are for the selected printer")
    {
        const AssignedConfigOptions result =
            assign({make_option("--start-gcode", {"MK4:G28"})}, {}, {0});
        REQUIRE(result.printers.size() == 1);
        CHECK_FALSE(result.printers[0].printer_index.has_value());
        CHECK(result.printers[0].printer_name.empty());
        CHECK(result.printers[0].options.at(0).arguments == Arguments{"MK4:G28"});
    }
}

TEST_CASE("A configuration value naming a printer holding no objects is warned about", "[cli]")
{
    const std::vector<std::string> printers{"MK4", "MK4"};

    SECTION("The value is assigned, with a warning")
    {
        const AssignedConfigOptions result =
            assign({make_option("--notes", {"MK4_2: prototype run"})}, printers, {0});
        REQUIRE(result.printers.size() == 1);
        CHECK(result.printers[0].printer_index == 1);
        CHECK(result.printers[0].options.at(0).arguments == Arguments{" prototype run"});
        REQUIRE(result.warnings.size() == 1);
        CHECK(result.warnings[0].starts_with("--notes \"MK4_2: prototype run\": "));
        CHECK(result.warnings[0].find("start the value with a colon") != std::string::npos);
    }

    SECTION("One warning per value naming a printer holding no objects")
    {
        const std::vector<std::string> three_printers{"MK4", "MK4", "MK4"};
        const std::vector<ConfigOptionValue> options{
            make_option("--notes", {"MK4_2:second"}),
            make_option("--notes", {"MK4_3:third"}),
            make_option("--start-gcode", {"MK4_3:G28"})
        };
        const AssignedConfigOptions result = assign(options, three_printers, {0});
        REQUIRE(result.warnings.size() == 3);
        CHECK(result.warnings[0].starts_with("--notes \"MK4_2:second\": "));
        CHECK(result.warnings[1].starts_with("--notes \"MK4_3:third\": "));
        CHECK(result.warnings[2].starts_with("--start-gcode \"MK4_3:G28\": "));

        // A value of the option for the printer holding objects: none for that option.
        std::vector<ConfigOptionValue> with_occupied = options;
        with_occupied.push_back(make_option("--notes", {"MK4:first"}));
        const AssignedConfigOptions occupied = assign(with_occupied, three_printers, {0});
        REQUIRE(occupied.warnings.size() == 1);
        CHECK(occupied.warnings[0].starts_with("--start-gcode \"MK4_3:G28\": "));
    }

    SECTION("Per option: none when the printer holding objects gets a value of the option")
    {
        const AssignedConfigOptions result = assign(
            {make_option("--notes", {"MK4_2:second"}),
             make_option("--notes", {"MK4:first"}),
             make_option("--start-gcode", {"MK4_2:G28"}),
             make_option("--layer-height", {"0.2"})},
            printers,
            {0}
        );
        REQUIRE(result.warnings.size() == 1);
        CHECK(result.warnings[0].starts_with("--start-gcode \"MK4_2:G28\": "));
    }

    SECTION("None with a leading colon, or for a printer holding objects")
    {
        CHECK(assign({make_option("--notes", {":MK4_2: prototype run"})}, printers, {0})
                  .warnings.empty());
        CHECK(assign({make_option("--notes", {"MK4_2:second"})}, printers, {1}).warnings.empty());
        CHECK(assign({make_option("--notes", {"MK4_2:second"})}, printers, {}).warnings.empty());
    }
}

TEST_CASE("A configuration option may be given once per printer", "[cli]")
{
    const std::vector<std::string> printers{"MK4", "XL"};

    SECTION("Twice for one printer is an error")
    {
        CHECK(
            assign_error(
                {make_option("--layer-height", {"MK4:0.2"}),
                 make_option("--layer-height", {"MK4:0.3"})},
                printers
            )
            == "--layer-height is given more than once for the printer MK4."
        );
        CHECK(
            assign_error(
                {make_option("--layer-height", {"0.2"}), make_option("--layer-height", {"0.3"})},
                printers
            )
            == "--layer-height is given more than once for the printer MK4."
        );
        CHECK(
            assign_error(
                {make_option("--temperatures", {"200"}, true),
                 make_option("--temperatures", {"MK4:210"}, true)},
                printers
            )
            == "--temperatures is given more than once for the printer MK4."
        );
    }

    SECTION("Several values of a list without a printer name are one list")
    {
        const AssignedConfigOptions result = assign(
            {make_option("--temperatures", {"200", "210"}, true),
             make_option("--temperatures", {"220"}, true),
             make_option("--temperatures", {":230"}, true)},
            printers
        );
        REQUIRE(result.printers.size() == 1);
        REQUIRE(result.printers[0].options.size() == 1);
        CHECK(result.printers[0].options[0].arguments == Arguments{"200", "210", "220", "230"});
    }

    SECTION("For every printer")
    {
        const AssignedConfigOptions result = assign(
            {make_option("--layer-height", {"MK4:0.2"}), make_option("--layer-height", {"XL:0.3"})},
            printers,
            {0, 1}
        );
        CHECK(result.printers.size() == 2);
    }
}

TEST_CASE("A job-wide configuration option takes no printer name", "[cli]")
{
    const std::vector<std::string> printers{"MK4", "XL"};

    SECTION("Given for every printer, also when several printers hold objects")
    {
        const AssignedConfigOptions result =
            assign({make_option("--output-filename-format", {"MK4_part.gcode"})}, printers, {0, 1});
        CHECK(result.printers.empty());
        REQUIRE(result.job_wide.size() == 1);
        CHECK(result.job_wide[0].arguments == Arguments{"MK4_part.gcode"});
    }

    SECTION("A printer name is an error")
    {
        const std::string error =
            assign_error({make_option("--output-filename-format", {"MK4:part.gcode"})}, printers);
        CHECK(error.find("takes no printer name") != std::string::npos);
        CHECK(error.find("--output-filename-format \":MK4:part.gcode\"") != std::string::npos);
    }

    SECTION("A leading colon keeps the text up to the first colon")
    {
        const AssignedConfigOptions result =
            assign({make_option("--output-filename-format", {":MK4:part.gcode"})}, printers);
        REQUIRE(result.job_wide.size() == 1);
        CHECK(result.job_wide[0].arguments == Arguments{"MK4:part.gcode"});
    }

    SECTION("Twice is an error")
    {
        CHECK(
            assign_error(
                {make_option("--output-filename-format", {"a.gcode"}),
                 make_option("--output-filename-format", {"b.gcode"})},
                printers
            )
            == "--output-filename-format is given more than once."
        );
    }
}

TEST_CASE("The text of a configuration value joins its arguments", "[cli]")
{
    CHECK(make_option("--x", {"a", "b"}).text() == "a,b");
}
