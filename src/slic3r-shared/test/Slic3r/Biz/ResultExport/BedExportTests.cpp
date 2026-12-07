#include "Slic3r/Biz/ResultExport/BedExport.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <boost/filesystem/path.hpp>

using namespace Slic3r::Biz::ResultExport;

namespace fs = boost::filesystem;

TEST_CASE("Bed number suffix is appended to the file name stem", "[ResultExport]")
{
    CHECK(with_bed_number_suffix(fs::path("out.gcode"), 1) == fs::path("out_bed1.gcode"));
    CHECK(
        with_bed_number_suffix(fs::path("dir") / "my.print.bgcode", 12)
        == fs::path("dir") / "my.print_bed12.bgcode"
    );
    CHECK(with_bed_number_suffix(fs::path("dir") / "out", 3) == fs::path("dir") / "out_bed3");
}

TEST_CASE("Printer name and bed number suffix is appended to the file name stem", "[ResultExport]")
{
    CHECK(with_bed_suffix(fs::path("out.gcode"), "MK4", 1) == fs::path("out_MK4_bed1.gcode"));
    CHECK(with_bed_suffix(fs::path("out.gcode"), "MK4", std::nullopt) == fs::path("out_MK4.gcode"));
    CHECK(with_bed_suffix(fs::path("out.gcode"), std::nullopt, 2) == fs::path("out_bed2.gcode"));
    // The suffix goes before the extension, also when the printer name contains a dot.
    CHECK(
        with_bed_suffix(fs::path("dir") / "out.bgcode", "MK3.5", 2)
        == fs::path("dir") / "out_MK3.5_bed2.bgcode"
    );
}

namespace {

/**
 * @brief Returns a project with printers of the given printer preset names.
 */
Slic3r::Domain::Project make_project(const std::vector<std::string>& names)
{
    Slic3r::Domain::Project project;
    for (const std::string& name : names) {
        auto config_container = std::make_unique<Slic3r::Domain::ConfigContainer>();
        config_container->mutable_selected_preset().hw_config.name = name;
        project.config_containers().push_back(std::move(config_container));
    }
    return project;
}

} // namespace

TEST_CASE("Printer names in output file names are safe and unique", "[ResultExport]")
{
    using Names = std::vector<std::string>;

    SECTION("Distinct names are kept")
    {
        CHECK(
            printer_names(make_project({"MK4S", "Original Prusa MK3.5"}))
            == Names{"MK4S", "Original Prusa MK3.5"}
        );
    }

    SECTION("Characters not allowed in file names are replaced, spaces at the ends removed")
    {
        CHECK(
            printer_names(make_project({" Bench: XL/5T ", "a<b>c\"d\\e|f?g*h\ti"}))
            == Names{"Bench_ XL_5T", "a_b_c_d_e_f_g_h_i"}
        );
        CHECK(printer_names(make_project({"", "  "})) == Names{"printer", "printer_2"});
        // A comma separates the beds given to --bed.
        CHECK(printer_names(make_project({"Line:1, XL"})) == Names{"Line_1_ XL"});
    }

    SECTION("Later printers of the same name get their position")
    {
        CHECK(
            printer_names(make_project({"MK4", "XL", "MK4", "MK4"}))
            == Names{"MK4", "XL", "MK4_3", "MK4_4"}
        );
        // Names made the same by replaced characters or letter case are the same name.
        CHECK(printer_names(make_project({"A/B", "A:B", "a_b"})) == Names{"A_B", "A_B_2", "a_b_3"});
        // Also the letter case of other scripts, as on case-insensitive file systems.
        CHECK(
            printer_names(make_project({"Étage", "étage", "ÉTAGE", "Etage"}))
            == Names{"Étage", "étage_2", "ÉTAGE_3", "Etage"}
        );
        CHECK(
            printer_names(make_project({"ΠΡΙΝΤΕΡ", "πρίντερ", "Πριντερ"}))
            == Names{"ΠΡΙΝΤΕΡ", "πρίντερ", "Πριντερ_3"}
        );
    }

    SECTION("A position does not make a name of another printer")
    {
        CHECK(
            printer_names(make_project({"MK4_3", "MK4", "MK4"})) == Names{"MK4_3", "MK4", "MK4_3_3"}
        );
        CHECK(
            printer_names(make_project({"MK4", "MK4", "MK4_2"})) == Names{"MK4", "MK4_2", "MK4_2_3"}
        );
    }

    SECTION("The name of one printer")
    {
        const Slic3r::Domain::Project project = make_project({"MK4", "MK4"});
        CHECK(printer_name(project, *project.config_containers()[1]) == "MK4_2");
    }
}

TEST_CASE("Printers are found by their names", "[ResultExport]")
{
    const auto found_index = [](const std::variant<std::size_t, std::string>& found)
    { return std::get_if<std::size_t>(&found) != nullptr ? std::get<std::size_t>(found) : 99; };

    SECTION("By the name in output file names first")
    {
        const Slic3r::Domain::Project project = make_project({"MK4", "MK4", "XL"});
        CHECK(found_index(find_printer(project, "MK4")) == 0);
        CHECK(found_index(find_printer(project, "MK4_2")) == 1);
        CHECK(found_index(find_printer(project, "XL")) == 2);
    }

    SECTION("By the printer preset name when no name in output file names matches")
    {
        const Slic3r::Domain::Project project = make_project({"MK4", "Bench/XL"});
        CHECK(found_index(find_printer(project, "Bench/XL")) == 1);
        CHECK(found_index(find_printer(project, "Bench_XL")) == 1);
    }

    SECTION("A printer preset name of several printers is ambiguous")
    {
        const Slic3r::Domain::Project project              = make_project({"Bench/XL", "Bench/XL"});
        const std::variant<std::size_t, std::string> found = find_printer(project, "Bench/XL");
        REQUIRE(std::holds_alternative<std::string>(found));
        CHECK(std::get<std::string>(found).find("Bench_XL, Bench_XL_2") != std::string::npos);
        CHECK(found_index(find_printer(project, "Bench_XL_2")) == 1);
    }

    SECTION("A name in output file names takes precedence over the printer preset name of another")
    {
        // The names in output file names are "MK4", "MK4_2" and "MK4_2_3".
        const Slic3r::Domain::Project project = make_project({"MK4", "MK4", "MK4_2"});
        CHECK(found_index(find_printer(project, "MK4")) == 0);
        CHECK(found_index(find_printer(project, "MK4_2")) == 1);
        CHECK(found_index(find_printer(project, "MK4_2_3")) == 2);

        // Also a name made by replaced characters: "Lab_ XL" and "Lab_ XL_2". The printer preset
        // name "Lab, XL" cannot be given to --bed, a comma separates the beds.
        const Slic3r::Domain::Project replaced = make_project({"Lab, XL", "Lab_ XL"});
        CHECK(found_index(find_printer(replaced, "Lab_ XL")) == 0);
        CHECK(found_index(find_printer(replaced, "Lab, XL")) == 0);
        CHECK(found_index(find_printer(replaced, "Lab_ XL_2")) == 1);
    }

    SECTION("Every printer is found by its name in output file names")
    {
        const std::vector<std::vector<std::string>> projects{
            {"MK4", "MK4", "MK4_2"},
            {"MK4_2", "MK4", "MK4"},
            {"MK4", "MK4_2", "MK4", "MK4_2_3", "MK4_3"},
            {"Lab, XL", "Lab_ XL", "Lab_ XL_1", "Lab: XL"},
            {"Lab, XL", "Lab_ XL", "Lab_ XL,2"},
            {"A/B", "A_B_1", "A_B", "a_b", "A_B_1_1"},
            {"", "printer", "printer_1", "  "},
            {"Étage", "étage", "étage_2", "ÉTAGE", "étage_2_2"},
            {"Σ ", "σ ", "σ", "ς"},
        };
        for (const std::vector<std::string>& preset_names : projects) {
            const std::vector<std::string> names = printer_names(preset_names);
            for (std::size_t index = 0; index < names.size(); ++index) {
                INFO("Printer " << index << " named " << names[index]);
                CHECK(found_index(find_printer(preset_names, names[index])) == index);
            }
        }
    }

    SECTION("A printer renamed by the case folding is found by its earlier name")
    {
        // The names were "Étage", "étage" and "étage_2"; "étage" is the same file name as "Étage"
        // on a case-insensitive file system, its printer is renamed to a name not taken earlier.
        const Slic3r::Domain::Project project = make_project({"Étage", "étage", "étage_2"});
        CHECK(printer_names(project) == std::vector<std::string>{"Étage", "étage_2_2", "étage_2"});
        CHECK(found_index(find_printer(project, "étage_2")) == 2);
        CHECK(found_index(find_printer(project, "étage_2_2")) == 1);
        CHECK(found_index(find_printer(project, "étage")) == 1);
        CHECK(found_index(find_printer(project, "Étage")) == 0);
        CHECK(names_printer(project, "étage"));

        // The earlier name "σ" takes precedence over the printer preset name of the third printer,
        // as before.
        const Slic3r::Domain::Project sigma = make_project({"Σ ", "σ ", "σ"});
        CHECK(printer_names(sigma) == std::vector<std::string>{"Σ", "σ_2", "σ_3"});
        CHECK(found_index(find_printer(sigma, "σ")) == 1);
        CHECK(found_index(find_printer(sigma, "σ_3")) == 2);
    }

    SECTION("By the printer preset names the project had")
    {
        // The printers as they were before their printer presets changed.
        const Slic3r::Domain::Project project = make_project({"XL", "MK4"});
        const std::vector<std::string> preset_names =
            printer_preset_names(make_project({"MK4", "XL"}));
        CHECK(preset_names == std::vector<std::string>{"MK4", "XL"});
        CHECK(found_index(find_printer(preset_names, "MK4")) == 0);
        CHECK(found_index(find_printer(project, "MK4")) == 1);
        CHECK(
            printer_names(std::vector<std::string>{"MK4", "MK4"})
            == std::vector<std::string>{"MK4", "MK4_2"}
        );
        CHECK(names_printer(preset_names, "XL"));
        CHECK_FALSE(names_printer(preset_names, "XL_2"));
    }

    SECTION("An unknown name is an error")
    {
        const Slic3r::Domain::Project project              = make_project({"MK4", "XL"});
        const std::variant<std::size_t, std::string> found = find_printer(project, "mk4");
        REQUIRE(std::holds_alternative<std::string>(found));
        CHECK(std::get<std::string>(found).find("MK4, XL") != std::string::npos);
    }
}

TEST_CASE("Printer names are told apart from other names", "[ResultExport]")
{
    // The names in output file names are "MK4", "MK4_2" and "Bench_ XL".
    const Slic3r::Domain::Project project = make_project({"MK4", "MK4", "Bench: XL"});
    CHECK(names_printer(project, "MK4"));
    CHECK(names_printer(project, "MK4_2"));
    CHECK(names_printer(project, "Bench: XL"));
    CHECK(names_printer(project, "Bench_ XL"));
    CHECK_FALSE(names_printer(project, "Bench"));
    CHECK_FALSE(names_printer(project, "mk4"));
    CHECK_FALSE(names_printer(project, "MK4_3"));
    CHECK_FALSE(names_printer(project, ""));
}
