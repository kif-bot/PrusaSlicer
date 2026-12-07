#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/CLI/ProfilePresetSelection.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/ResultExport/BedExport.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

using Slic3r::App::PrinterProfilePresets;
using Slic3r::App::PrinterProfileValue;
using Slic3r::Domain::Project;

namespace {

/**
 * @brief Returns a project without objects with printers of the given printer preset names.
 */
Project make_project(const std::vector<std::string>& names)
{
    Project project;
    for (const std::string& name : names) {
        auto config_container = std::make_unique<Slic3r::Domain::ConfigContainer>();
        config_container->mutable_selected_preset().hw_config.name = name;
        project.config_containers().push_back(std::move(config_container));
    }
    return project;
}

/**
 * @brief Reads @p value, which has to be read without an error.
 */
PrinterProfileValue read(const Project& project, const std::string& value)
{
    const tl::expected<PrinterProfileValue, std::string> result =
        Slic3r::App::read_printer_prefix(project, value);
    INFO(value);
    REQUIRE(result.has_value());
    return result.value();
}

/**
 * @brief Returns the error of reading @p value, which has to fail.
 */
std::string read_error(const Project& project, const std::string& value)
{
    const tl::expected<PrinterProfileValue, std::string> result =
        Slic3r::App::read_printer_prefix(project, value);
    INFO(value);
    REQUIRE_FALSE(result.has_value());
    return result.error();
}

/**
 * @brief Assigns the profile values of @p input to the printers of @p project, named by the names
 * the project has.
 */
tl::expected<std::vector<PrinterProfilePresets>, std::string> assign(
    const Slic3r::App::InputParams& input,
    const Project* project,
    const std::size_t selected_printer
)
{
    return Slic3r::App::assign_profile_presets(
        input,
        project,
        project == nullptr ?
            std::vector<std::string>{} :
            Slic3r::Biz::ResultExport::printer_preset_names(*project),
        selected_printer
    );
}

} // namespace

TEST_CASE("A profile value may start with the name of a printer", "[cli]")
{
    SECTION("By the printer name in file names or the printer preset name")
    {
        const Project project = make_project({"MK4", "MK4", "Bench/XL"});
        CHECK(read(project, "MK4:0.20mm SPEED").printer_index == 0);
        CHECK(read(project, "MK4:0.20mm SPEED").profile == "0.20mm SPEED");
        CHECK(read(project, "MK4_2:0.20mm SPEED").printer_index == 1);
        CHECK(read(project, "Bench/XL:PLA").printer_index == 2);
        CHECK(read(project, "Bench_XL:PLA").printer_index == 2);
        // Spaces around the printer name are ignored, the profile is kept as given.
        CHECK(read(project, " MK4_2 : PLA").printer_index == 1);
        CHECK(read(project, " MK4_2 : PLA").profile == " PLA");
    }

    SECTION("A value naming no printer is a profile name as a whole")
    {
        const Project project = make_project({"MK4"});
        for (const std::string value : {"0.20mm SPEED", "XL:PLA", " :PLA", "mk4:PLA", "MK4", ""}) {
            const PrinterProfileValue result = read(project, value);
            CHECK_FALSE(result.printer_index.has_value());
            CHECK(result.profile == value);
        }
    }

    SECTION("The printer name ends at the first colon")
    {
        const Project project = make_project({"Bench: XL", "MK4", "A", "A:B"});
        CHECK(read(project, "MK4:Profile: with a colon").printer_index == 1);
        CHECK(read(project, "MK4:Profile: with a colon").profile == "Profile: with a colon");
        CHECK(read(project, "A:B:X").printer_index == 2);
        CHECK(read(project, "A:B:X").profile == "B:X");
        // A printer preset name with a colon is not a printer name, the name in file names is.
        CHECK_FALSE(read(project, "Bench: XL:0.20mm").printer_index.has_value());
        CHECK(read(project, "Bench: XL:0.20mm").profile == "Bench: XL:0.20mm");
        CHECK(read(project, "Bench_ XL:0.20mm").printer_index == 0);
        CHECK(read(project, "Bench_ XL:0.20mm").profile == "0.20mm");
        CHECK(read(project, "A_B:X").printer_index == 3);
    }

    SECTION("A leading colon gives no printer, the value follows it")
    {
        const Project project = make_project({"MK4"});
        CHECK_FALSE(read(project, ":MK4:PLA").printer_index.has_value());
        CHECK(read(project, ":MK4:PLA").profile == "MK4:PLA");
        CHECK_FALSE(read(project, "::PLA").printer_index.has_value());
        CHECK(read(project, "::PLA").profile == ":PLA");
        CHECK(read(project, ":").profile.empty());
        CHECK(read(project, "MK4::PLA").printer_index == 0);
        CHECK(read(project, "MK4::PLA").profile == ":PLA");
    }

    SECTION("An ambiguous printer name is an error")
    {
        const Project project   = make_project({"Bench/XL", "Bench/XL"});
        const std::string error = read_error(project, "Bench/XL:PLA");
        CHECK(error.find("Bench_XL, Bench_XL_2") != std::string::npos);
        CHECK(read(project, "Bench_XL_2:PLA").printer_index == 1);
    }
}

TEST_CASE("A profile list is split at commas as the command line did", "[cli]")
{
    using Values = std::vector<std::string>;
    CHECK(Slic3r::App::split_profile_list("PLA") == Values{"PLA"});
    CHECK(Slic3r::App::split_profile_list("") == Values{""});
    CHECK(Slic3r::App::split_profile_list("PLA,PETG") == Values{"PLA", "PETG"});
    CHECK(Slic3r::App::split_profile_list(",PLA,,PETG,") == Values{"PLA", "PETG"});
    CHECK(Slic3r::App::split_profile_list(",") == Values{});
    CHECK(Slic3r::App::split_profile_list("PLA, PETG") == Values{"PLA", " PETG"});
}

TEST_CASE("A value naming a printer holding no objects is warned about", "[cli]")
{
    using Slic3r::App::GivenPrinterValue;
    using Slic3r::App::unoccupied_printer_warnings;
    const std::vector<std::string> names{"MK4", "MK4_2"};
    const GivenPrinterValue
        named_empty{.value = "MK4_2: prototype run", .printer_index = 1, .named_printer = true};

    SECTION("When the only printer holding objects gets no value")
    {
        const std::vector<std::string> warnings =
            unoccupied_printer_warnings("--notes", {named_empty}, names, {0});
        REQUIRE(warnings.size() == 1);
        CHECK(
            warnings.front()
            == "--notes \"MK4_2: prototype run\": The value is for the printer MK4_2, which holds "
               "no objects, and the printer MK4 holding the objects gets no value of --notes. If "
               "the text before the first colon is not meant as a printer name, start the value "
               "with a colon: the text after that colon is the value as it is."
        );
    }

    SECTION("Not when the printer holding objects gets a value, named or not")
    {
        const GivenPrinterValue
            named_occupied{.value = "MK4:first", .printer_index = 0, .named_printer = true};
        const GivenPrinterValue
            unnamed{.value = "first", .printer_index = 0, .named_printer = false};
        CHECK(unoccupied_printer_warnings("--notes", {named_empty, named_occupied}, names, {0})
                  .empty());
        CHECK(unoccupied_printer_warnings("--notes", {unnamed, named_empty}, names, {0}).empty());
    }

    SECTION("Not when the value names no printer, or not exactly one printer holds objects")
    {
        const GivenPrinterValue
            colon{.value = ":MK4_2: prototype run", .printer_index = 0, .named_printer = false};
        CHECK(unoccupied_printer_warnings("--notes", {colon}, names, {0}).empty());
        CHECK(unoccupied_printer_warnings("--notes", {named_empty}, names, {}).empty());
        CHECK(unoccupied_printer_warnings("--notes", {named_empty}, {"MK4", "MK4_2", "XL"}, {0, 2})
                  .empty());
        CHECK(unoccupied_printer_warnings("--notes", {named_empty}, names, {1}).empty());
    }
}

TEST_CASE("Profile values are assigned to the printers", "[cli]")
{
    using Values = std::vector<std::string>;

    SECTION("Without printers the values are used as they are")
    {
        Slic3r::App::InputParams input;
        input.printer_profile_presets  = {"MK4:Original Prusa MK4"};
        input.print_profile_presets    = {":0.20mm: SPEED"};
        input.material_profile_presets = {"PLA,PETG", "ASA"};
        input.tool_profile_presets     = {"T0", "T1"};

        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            assign(input, nullptr, 0);
        REQUIRE(result.has_value());
        REQUIRE(result->size() == 1);
        const PrinterProfilePresets& presets = result->front();
        CHECK_FALSE(presets.printer_index.has_value());
        CHECK(presets.request.printer_profile_name == "MK4:Original Prusa MK4");
        // A leading colon only marks a value without a printer.
        CHECK(presets.request.print_profile_name == "0.20mm: SPEED");
        CHECK(presets.request.material_profile_names == Values{"PLA", "PETG", "ASA"});
        CHECK(presets.request.tool_profile_names == Values{"T0", "T1"});
    }

    SECTION("A value naming the printer of the project is for the selected printer")
    {
        const Project project = make_project({"MK4"});
        Slic3r::App::InputParams input;
        input.printer_profile_presets  = {"MK4:Original Prusa XL"};
        input.print_profile_presets    = {"0.20mm SPEED"};
        input.material_profile_presets = {"MK4:PLA,PETG"};

        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            assign(input, &project, 0);
        REQUIRE(result.has_value());
        REQUIRE(result->size() == 1);
        const PrinterProfilePresets& presets = result->front();
        CHECK(presets.printer_index == 0);
        CHECK(presets.printer_name == "MK4");
        CHECK(presets.request.printer_profile_name == "Original Prusa XL");
        CHECK(presets.request.print_profile_name == "0.20mm SPEED");
        CHECK(presets.request.material_profile_names == Values{"PLA", "PETG"});
    }

    SECTION("Two values for one printer are an error")
    {
        const Project project = make_project({"MK4", "XL"});
        const auto error      = [&project](const Slic3r::App::InputParams& input)
        {
            const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
                assign(input, &project, 0);
            REQUIRE_FALSE(result.has_value());
            return result.error();
        };

        Slic3r::App::InputParams print_twice;
        print_twice.print_profile_presets = {"0.20mm SPEED", "MK4:0.15mm SPEED"};
        CHECK(
            error(print_twice).find("--print-profile is given more than once") != std::string::npos
        );

        Slic3r::App::InputParams printer_twice;
        printer_twice.printer_profile_presets = {"MK4:Original Prusa MK4", "Original Prusa XL"};
        CHECK(
            error(printer_twice).find("--printer-profile is given more than once")
            != std::string::npos
        );

        Slic3r::App::InputParams materials;
        materials.material_profile_presets = {"PLA", "MK4:PETG"};
        CHECK(
            error(materials).find("--material-profile is given more than once") != std::string::npos
        );

        Slic3r::App::InputParams tools;
        tools.tool_profile_presets = {"MK4:T0", "T1"};
        CHECK(
            error(tools).find("--tool-print-profile is given more than once") != std::string::npos
        );

        // Several lists without a printer name are one list.
        Slic3r::App::InputParams lists;
        lists.material_profile_presets = {"PLA", "PETG"};
        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            assign(lists, &project, 0);
        REQUIRE(result.has_value());
        CHECK(result->front().request.material_profile_names == Values{"PLA", "PETG"});
    }

    SECTION("A value naming a printer is for it, also when no printer holds objects")
    {
        const Project project = make_project({"MK4", "XL"});
        Slic3r::App::InputParams input;
        input.printer_profile_presets  = {"MK4:Original Prusa MK4", "XL:Original Prusa XL"};
        input.print_profile_presets    = {"XL:0.20mm SPEED", "MK4:0.15mm SPEED"};
        input.material_profile_presets = {"MK4:PLA", "XL:PETG"};

        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            assign(input, &project, 0);
        REQUIRE(result.has_value());
        REQUIRE(result->size() == 2);
        CHECK(result->at(0).printer_index == 0);
        CHECK(result->at(0).request.printer_profile_name == "Original Prusa MK4");
        CHECK(result->at(0).request.print_profile_name == "0.15mm SPEED");
        CHECK(result->at(0).request.material_profile_names == Values{"PLA"});
        CHECK(result->at(1).printer_index == 1);
        CHECK(result->at(1).printer_name == "XL");
        CHECK(result->at(1).request.printer_profile_name == "Original Prusa XL");
        CHECK(result->at(1).request.print_profile_name == "0.20mm SPEED");
        CHECK(result->at(1).request.material_profile_names == Values{"PETG"});
    }

    SECTION(
        "A value without a printer name is for the selected printer when no printer holds "
        "objects"
    )
    {
        const Project project = make_project({"MK4", "XL"});
        Slic3r::App::InputParams input;
        input.printer_profile_presets = {"Original Prusa XL"};
        input.print_profile_presets   = {"XL:0.20mm SPEED"};

        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            assign(input, &project, 1);
        REQUIRE(result.has_value());
        REQUIRE(result->size() == 1);
        CHECK(result->front().printer_index == 1);
        CHECK(result->front().request.printer_profile_name == "Original Prusa XL");
        CHECK(result->front().request.print_profile_name == "0.20mm SPEED");
    }

    SECTION("The values name the printers by the given names, not by the names of the project")
    {
        const Project project = make_project({"Renamed MK4"});
        Slic3r::App::InputParams input;
        input.print_profile_presets = {"MK4:0.20mm SPEED"};

        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            Slic3r::App::assign_profile_presets(input, &project, {"MK4"}, 0);
        REQUIRE(result.has_value());
        REQUIRE(result->size() == 1);
        CHECK(result->front().printer_index == 0);
        CHECK(result->front().printer_name == "MK4");
        CHECK(result->front().request.print_profile_name == "0.20mm SPEED");
    }

    SECTION("An error names the option and its value")
    {
        const Project project = make_project({"Bench/XL", "Bench/XL"});
        Slic3r::App::InputParams input;
        input.print_profile_presets = {"Bench/XL:X"};
        const tl::expected<std::vector<PrinterProfilePresets>, std::string> result =
            assign(input, &project, 0);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error().starts_with("--print-profile \"Bench/XL:X\": "));
    }
}
