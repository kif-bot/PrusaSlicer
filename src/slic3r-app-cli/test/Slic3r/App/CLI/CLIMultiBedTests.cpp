#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/CLI/CLIRuntime.hpp"
#include "Slic3r/App/CLI/LoadPrintData.hpp"
#include "Slic3r/App/CLI/ProcessTransform.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <streambuf>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>

#ifndef _WIN32
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

using Slic3r::Domain::Project;
using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Vec3d;

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

/**
 * @brief Returns the bounding box of the bed of the printer of @p profile_set.
 */
Domain::BoundingBox2d bed_bounding_box(const TestProfileSet& profile_set)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path     = write_cube_stl(temp_dir.path(), "cube.stl", 10.);
    const fs::path exported_3mf_path = temp_dir.path() / "cube.3mf";

    App::InitParams export_params = make_params(profile_set);
    export_params.input.input_files.push_back(cube_stl_path.string());
    export_params.action.export_3mf = true;
    export_params.misc.output       = exported_3mf_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    const Project project = Biz::FileLoadingLogic::
        load_file_as_project(exported_3mf_path, Domain::Preset::Bundle{}, nullptr);
    return project.config_containers().front()->bed().contour_aabb();
}

/**
 * @brief Writes two flat boxes, each covering more than a half of the bed in both directions, so
 * that no two of them fit on one bed. Returns their paths.
 */
std::vector<std::string>
write_boxes_for_two_beds(const fs::path& directory, const TestProfileSet& profile_set)
{
    const Domain::BoundingBox2d bed = bed_bounding_box(profile_set);
    const Vec2d size                = (bed.max - bed.min) * 0.6;
    return {
        write_box_stl(directory, "box_a.stl", Vec3d{size.x(), size.y(), 2.}).string(),
        write_box_stl(directory, "box_b.stl", Vec3d{size.x(), size.y(), 2.}).string()
    };
}

/**
 * @brief Returns the selection of the beds @p numbers, as --bed gives them without printer names.
 */
std::vector<App::BedSelection> bed_numbers(const std::initializer_list<uint32_t> numbers)
{
    std::vector<App::BedSelection> result;
    for (const uint32_t number : numbers) {
        result.push_back({.printer_name = std::nullopt, .bed_number = number});
    }
    return result;
}

/**
 * @brief Tells whether the file system of @p directory tells apart names differing only in case.
 */
bool is_case_sensitive(const fs::path& directory)
{
    const fs::path probe = directory / "case-probe";
    boost::nowide::ofstream(probe.string()).close();
    const bool result = !fs::exists(directory / "CASE-PROBE");
    fs::remove(probe);
    return result;
}

} // namespace

TEST_CASE("CLI exports one G-code per bed when merged objects do not fit one bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params     = make_params(profile_set);
    slice_params.input.input_files   = write_boxes_for_two_beds(temp_dir.path(), profile_set);
    slice_params.transform.merge     = true;
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = (output_dir / "print.gcode").string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    CHECK(
        list_file_names(output_dir)
        == std::vector<std::string>{"print_bed1.gcode", "print_bed2.gcode"}
    );
}

TEST_CASE("CLI exports one G-code per bed of a multi-bed 3MF project", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const fs::path project_path       = temp_dir.path() / "two_beds.3mf";
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = write_boxes_for_two_beds(temp_dir.path(), profile_set);
    export_params.transform.merge   = true;
    export_params.action.export_3mf = true;
    export_params.misc.output       = project_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    // The 3MF keeps both beds, everything else comes from the project.
    App::InitParams slice_params;
    slice_params.input.input_files.push_back(project_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = output_dir.string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    const std::vector<std::string> file_names = list_file_names(output_dir);
    REQUIRE(file_names.size() == 2);
    // The bed number is appended to the name made from the output filename format.
    CHECK(fs::path(file_names[0]).stem().string().ends_with("_bed1"));
    CHECK(fs::path(file_names[1]).stem().string().ends_with("_bed2"));
}

TEST_CASE(
    "CLI exports one SLA archive per bed when merged objects do not fit one bed",
    "[cli][sla][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_sla_profile_sets().front();
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params   = make_params(profile_set);
    slice_params.input.input_files = write_boxes_for_two_beds(temp_dir.path(), profile_set);
    slice_params.transform.merge   = true;
    slice_params.action.export_sla = true;
    slice_params.misc.output       = (output_dir / "print.sl1").string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    REQUIRE(
        list_file_names(output_dir) == std::vector<std::string>{"print_bed1.sl1", "print_bed2.sl1"}
    );
    for (const std::string job_name : {"print_bed1", "print_bed2"}) {
        const std::optional<std::string> config_ini =
            read_zip_entry(output_dir / (job_name + ".sl1"), "config.ini");
        REQUIRE(config_ini.has_value());
        CHECK(config_ini->find("jobDir = " + job_name + "\n") != std::string::npos);
    }
}

TEST_CASE("CLI fails for an object outside of every bed with --dont-arrange", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const Vec2d bed_center            = (bed.min + bed.max) / 2.;
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params = make_params(profile_set);
    // One box on the first bed, the other one far to the right of it.
    slice_params.input.input_files = {
        write_box_stl(
            temp_dir.path(),
            "inside.stl",
            Vec3d{10., 10., 2.},
            Vec3d{bed_center.x(), bed_center.y(), 0.}
        )
            .string(),
        write_box_stl(
            temp_dir.path(),
            "outside.stl",
            Vec3d{10., 10., 2.},
            Vec3d{bed.max.x() + (bed.max.x() - bed.min.x()), bed_center.y(), 0.}
        )
            .string()
    };
    slice_params.transform.merge        = true;
    slice_params.transform.dont_arrange = true;
    slice_params.action.export_gcode    = true;
    slice_params.misc.output            = (output_dir / "print.gcode").string();

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK(list_file_names(output_dir).empty());
}

namespace {

/**
 * @brief Writes a 3MF project with two objects arranged onto two beds and returns its path.
 */
fs::path write_two_bed_project(const fs::path& directory, const TestProfileSet& profile_set)
{
    const fs::path project_path = directory / "two_beds.3mf";

    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = write_boxes_for_two_beds(directory, profile_set);
    export_params.transform.merge   = true;
    export_params.action.export_3mf = true;
    export_params.misc.output       = project_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    return project_path;
}

/**
 * @brief Returns the parameters slicing @p project_path into the G-code @p output.
 */
App::InitParams make_project_slice_params(const fs::path& project_path, const fs::path& output)
{
    App::InitParams slice_params;
    slice_params.input.input_files.push_back(project_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = output.string();
    return slice_params;
}

/**
 * @brief Returns the value of the string option @p key given on the command line as @p value, which
 * may start with a printer name. Converted as the command line converts a string option of the
 * printer or print settings.
 */
App::ConfigOptionValue make_string_option(const std::string& key, const std::string& value)
{
    App::ConfigOptionValue result;
    result.option = "--" + key;
    std::ranges::replace(result.option, '_', '-');
    result.key       = key;
    result.arguments = {value};
    result.job_wide  = key == "output_filename_format";
    result.convert   = std::make_shared<const App::ConfigOptionConversion>(
        [key](
            const Domain::PrinterTechnology technology,
            const std::vector<std::string>& arguments,
            bool
        ) -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            const auto convert =
                [&key, &arguments](const Domain::ConfigBox& first, const Domain::ConfigBox& second)
                -> std::optional<Domain::ConfigItem>
            {
                const Domain::ConfigItem* item = first.items.find(key);
                if (item == nullptr) {
                    item = second.items.find(key);
                }
                if (item == nullptr) {
                    return std::nullopt;
                }
                Domain::ConfigItem result{*item};
                result.set(arguments.at(0));
                return result;
            };
            if (technology == Domain::PrinterTechnology::FFF) {
                const Domain::ConfigPackFDM config_pack;
                return convert(config_pack.print, config_pack.printer);
            }
            const Domain::ConfigPackSLA config_pack;
            return convert(config_pack.sla_print_settings, config_pack.sla_printer_settings);
        }
    );
    return result;
}

/**
 * @brief Returns the output filename format given on the command line as @p value.
 */
App::ConfigOptionValue make_output_filename_format(const std::string& value)
{
    return make_string_option("output_filename_format", value);
}

} // namespace

TEST_CASE("CLI slices the beds selected by --bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path project_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params =
        make_project_slice_params(project_path, output_dir / "print.gcode");

    SECTION("A single bed is exported exactly into --output")
    {
        slice_params.misc.beds = bed_numbers({2});
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("Several beds get the bed number")
    {
        slice_params.misc.beds = bed_numbers({2, 1, 2});
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == std::vector<std::string>{"print_bed1.gcode", "print_bed2.gcode"}
        );
    }

    SECTION("A bed that does not exist is an error")
    {
        slice_params.misc.beds = bed_numbers({1, 3});
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI keeps the bed numbers of a project with an empty bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // Three objects on three beds.
    const fs::path three_bed_path   = temp_dir.path() / "three_beds.3mf";
    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = write_boxes_for_two_beds(temp_dir.path(), profile_set);
    export_params.input.input_files.push_back(export_params.input.input_files.front());
    export_params.transform.merge   = true;
    export_params.action.export_3mf = true;
    export_params.misc.output       = three_bed_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    // Remove the object of the middle bed, the beds are laid out along X.
    Project project = Biz::FileLoadingLogic::
        load_file_as_project(three_bed_path, Domain::Preset::Bundle{}, nullptr);
    REQUIRE(project.config_containers().front()->bed_instances().size() == 3);
    std::vector<Domain::ModelObject*> objects = project.model().objects;
    REQUIRE(objects.size() == 3);
    std::ranges::sort(
        objects,
        [](const Domain::ModelObject* a, const Domain::ModelObject* b)
        { return a->instances.front()->get_offset().x() < b->instances.front()->get_offset().x(); }
    );
    REQUIRE(project.model().delete_object(objects[1]));
    const fs::path project_path = temp_dir.path() / "empty_bed.3mf";
    store_3mf(project_path.string(), project);

    App::InitParams slice_params =
        make_project_slice_params(project_path, output_dir / "print.gcode");

    SECTION("The empty bed is skipped")
    {
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == std::vector<std::string>{"print_bed1.gcode", "print_bed3.gcode"}
        );
    }

    SECTION("Selecting the empty bed is an error")
    {
        slice_params.misc.beds = bed_numbers({2});
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI names the bed outputs by the output filename format", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path project_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params = make_project_slice_params(project_path, output_dir);

    SECTION("The format with the bed number gets no suffix")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("part{bed_number}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir) == std::vector<std::string>{"part1.gcode", "part2.gcode"}
        );
    }

    SECTION("The physical printer placeholder is empty without a physical printer")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("part{physical_printer_preset}{bed_number}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir) == std::vector<std::string>{"part1.gcode", "part2.gcode"}
        );
    }

    SECTION("The format without the bed number gets the suffix")
    {
        slice_params.config_options.push_back(make_output_filename_format("part.gcode"));
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == std::vector<std::string>{"part_bed1.gcode", "part_bed2.gcode"}
        );
    }

    SECTION("A format reading the bed number only as a text gets the suffix")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("{\"bed_number\"}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == std::vector<std::string>{"bed_number_bed1.gcode", "bed_number_bed2.gcode"}
        );
    }

    SECTION("Names known before slicing that collide are an error before slicing")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("part{bed_number - bed_number}.gcode")
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("Names made from slicing statistics that collide are an error before any write")
    {
        slice_params.config_options.push_back(make_output_filename_format(
            "part{bed_number - bed_number}{total_toolchanges * 0}.gcode"
        ));
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("A collision found after slicing leaves no file behind and keeps the existing ones")
    {
        {
            boost::nowide::ofstream existing((output_dir / "existing.gcode").string());
            existing << "previous result";
        }
        // Bed 1 is named before slicing, bed 2 after slicing.
        slice_params.config_options.push_back(make_output_filename_format(
            "{if bed_number == 2}part{total_toolchanges * 0}{else}part0{endif}.gcode"
        ));
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"existing.gcode"});
        boost::nowide::ifstream existing((output_dir / "existing.gcode").string());
        std::string content;
        std::getline(existing, content);
        CHECK(content == "previous result");
    }

    SECTION("Names differing only in case are one file only where the file system ignores case")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("{if bed_number == 1}Part{else}part{endif}.gcode")
        );
        if (is_case_sensitive(output_dir)) {
            CHECK(App::CLI::run(slice_params) == EXIT_SUCCESS);
            CHECK(
                list_file_names(output_dir) == std::vector<std::string>{"Part.gcode", "part.gcode"}
            );
        } else {
            CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
            CHECK(list_file_names(output_dir).empty());
        }
    }

    SECTION("Names differing by a parent directory reference are one file")
    {
        fs::create_directories(output_dir / "sub");
        slice_params.config_options.push_back(
            make_output_filename_format("{if bed_number == 1}part{else}sub/../part{endif}.gcode")
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("Names in a directory and in a symbolic link to it are one file")
    {
        fs::create_directories(output_dir / "real");
        boost::system::error_code link_error;
        fs::create_directory_symlink(output_dir / "real", output_dir / "alias", link_error);
        if (link_error) {
            SKIP("Symbolic links cannot be created: " << link_error.message());
        }
        slice_params.config_options.push_back(
            make_output_filename_format("{if bed_number == 1}real{else}alias{endif}/part.gcode")
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(fs::is_empty(output_dir / "real"));
    }

    SECTION("A symbolic link to a file in a removed directory and its other name are one file")
    {
        fs::create_directories(output_dir / "sub");
        boost::system::error_code link_error;
        fs::create_symlink("retired/job.gcode", output_dir / "job.gcode", link_error);
        if (link_error) {
            SKIP("Symbolic links cannot be created: " << link_error.message());
        }
        slice_params.config_options.push_back(
            make_output_filename_format("{if bed_number == 1}job{else}sub/../job{endif}.gcode")
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
        CHECK(fs::read_symlink(output_dir / "job.gcode") == fs::path("retired/job.gcode"));
    }

    SECTION("A name and a symbolic link to it are one file, also before the file exists")
    {
        boost::system::error_code link_error;
        fs::create_symlink(output_dir / "part.gcode", output_dir / "alias.gcode", link_error);
        if (link_error) {
            SKIP("Symbolic links cannot be created: " << link_error.message());
        }
        // Whichever of them is named first.
        for (const std::string format :
             {"{if bed_number == 1}part{else}alias{endif}.gcode",
              "{if bed_number == 1}alias{else}part{endif}.gcode"})
        {
            INFO(format);
            App::InitParams params = slice_params;
            params.config_options.push_back(make_output_filename_format(format));
            CHECK(App::CLI::run(params) == EXIT_FAILURE);
            CHECK_FALSE(fs::exists(output_dir / "part.gcode"));
            CHECK(fs::is_symlink(output_dir / "alias.gcode"));
        }
    }
}

TEST_CASE("CLI does not export several input models into one file", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams export_params   = make_params(resolved_profile_sets().front());
    export_params.input.input_files = {
        write_cube_stl(temp_dir.path(), "cube_a.stl", 20.).string(),
        write_cube_stl(temp_dir.path(), "cube_b.stl", 20.).string()
    };
    export_params.action.export_stl = true;
    export_params.misc.output       = (output_dir / "model.stl").string();

    CHECK(App::CLI::run(export_params) == EXIT_FAILURE);
    CHECK(list_file_names(output_dir).empty());
}

TEST_CASE(
    "CLI exports input models differing in case where the file system tells them apart",
    "[cli]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path input_dir  = temp_dir.path() / "in";
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(input_dir / "a");
    fs::create_directories(input_dir / "b");
    fs::create_directories(output_dir);

    App::InitParams export_params   = make_params(resolved_profile_sets().front());
    export_params.input.input_files = {
        write_cube_stl(input_dir / "a", "Part.stl", 20.).string(),
        write_cube_stl(input_dir / "b", "part.stl", 20.).string()
    };
    export_params.action.export_stl = true;
    export_params.misc.output       = output_dir.string();

    if (is_case_sensitive(output_dir)) {
        CHECK(App::CLI::run(export_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"Part.stl", "part.stl"});
    } else {
        CHECK(App::CLI::run(export_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI does not export several inputs into one file named by the format", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params   = make_params(resolved_profile_sets().front());
    slice_params.input.input_files = {
        write_cube_stl(temp_dir.path(), "cube_a.stl", 20.).string(),
        write_cube_stl(temp_dir.path(), "cube_b.stl", 20.).string()
    };
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = output_dir.string();
    slice_params.config_options.push_back(make_output_filename_format("part.gcode"));

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK(list_file_names(output_dir).empty());
}

TEST_CASE("CLI does not export several inputs into one file", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params   = make_params(resolved_profile_sets().front());
    slice_params.input.input_files = {
        write_cube_stl(temp_dir.path(), "cube_a.stl", 20.).string(),
        write_cube_stl(temp_dir.path(), "cube_b.stl", 20.).string()
    };
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = (output_dir / "print.gcode").string();

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK(list_file_names(output_dir).empty());
}

TEST_CASE("CLI centers the objects of every bed on their bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params     = make_params(profile_set);
    slice_params.input.input_files   = write_boxes_for_two_beds(temp_dir.path(), profile_set);
    slice_params.transform.merge     = true;
    slice_params.transform.center    = (bed.min + bed.max) / 2.;
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = (output_dir / "print.gcode").string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    CHECK(
        list_file_names(output_dir)
        == std::vector<std::string>{"print_bed1.gcode", "print_bed2.gcode"}
    );
}

TEST_CASE("CLI arrange rotates the objects with --arrange-rotations", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // A thin bar longer than the bed fits only diagonally.
    const double bar_length = 1.1 * std::max(bed.max.x() - bed.min.x(), bed.max.y() - bed.min.y());
    App::InitParams slice_params   = make_params(profile_set);
    slice_params.input.input_files = {
        write_box_stl(temp_dir.path(), "bar.stl", Vec3d{bar_length, 5., 2.}).string()
    };
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = (output_dir / "print.gcode").string();

    SECTION("Without rotations, the bar does not fit")
    {
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("With rotations, the bar is rotated onto the bed")
    {
        slice_params.transform.arrange_rotations = true;
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }
}

namespace {

/**
 * @brief Changes the working directory for the scope.
 */
class ScopedCurrentPath final
{
public:
    explicit ScopedCurrentPath(const fs::path& path) : m_previous_path(fs::current_path())
    {
        fs::current_path(path);
    }

    ~ScopedCurrentPath()
    {
        boost::system::error_code error;
        fs::current_path(m_previous_path, error);
    }

    ScopedCurrentPath(const ScopedCurrentPath&)            = delete;
    ScopedCurrentPath& operator=(const ScopedCurrentPath&) = delete;

private:
    fs::path m_previous_path;
};

/**
 * @brief Tells whether the file is a binary G-code, it starts with the binary G-code magic.
 */
bool is_binary_gcode(const fs::path& path)
{
    boost::nowide::ifstream stream(path.string(), std::ios::binary);
    std::string magic(4, '\0');
    stream.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    return stream && magic == "GCDE";
}

/**
 * @brief Tells whether the file is an ASCII G-code: text starting with a comment line, holding
 * moves.
 */
bool is_ascii_gcode(const fs::path& path)
{
    boost::nowide::ifstream stream(path.string(), std::ios::binary);
    std::ostringstream content;
    content << stream.rdbuf();
    const std::string text = content.str();
    return text.starts_with(";") && text.find("\nG1 ") != std::string::npos;
}

/**
 * @brief Returns the printer option binary_gcode ("Supports binary G-code") given on the command
 * line, as --binary-gcode or --no-binary-gcode.
 */
App::ConfigOptionValue make_binary_gcode_option(const bool supported)
{
    App::ConfigOptionValue result;
    result.option  = supported ? "--binary-gcode" : "--no-binary-gcode";
    result.key     = "binary_gcode";
    result.convert = std::make_shared<const App::ConfigOptionConversion>(
        [supported](const Domain::PrinterTechnology, const std::vector<std::string>&, bool)
            -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            const Domain::ConfigPackFDM config_pack;
            const Domain::ConfigItem* item = config_pack.printer.items.find("binary_gcode");
            REQUIRE(item != nullptr);
            Domain::ConfigItem result{*item};
            result.set(supported);
            return result;
        }
    );
    return result;
}

} // namespace

TEST_CASE("CLI writes --output given as a bare file name", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path working_dir = temp_dir.path() / "work";
    fs::create_directories(working_dir);

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = "out.gcode";

    const ScopedCurrentPath current_path(working_dir);
    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    CHECK(list_file_names(working_dir) == std::vector<std::string>{"out.gcode"});
}

TEST_CASE(
    "CLI replaces a symbolic link to a file in a removed directory by the G-code",
    "[cli][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    // The link names the result of an earlier export in a directory removed since.
    boost::system::error_code link_error;
    fs::create_symlink("retired/job.gcode", output_dir / "job.gcode", link_error);
    if (link_error) {
        SKIP("Symbolic links cannot be created: " << link_error.message());
    }

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;
    slice_params.config_options.push_back(make_output_filename_format("stage.gcode"));
    slice_params.misc.output = (output_dir / "job.gcode").string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    CHECK_FALSE(fs::is_symlink(output_dir / "job.gcode"));
    CHECK(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
    CHECK(fs::file_size(output_dir / "job.gcode") > 0);
    CHECK_FALSE(fs::exists(output_dir / "retired"));
}

TEST_CASE("CLI encodes the G-code by the name of the output", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // A printer supporting binary G-code: the extension of the output decides the format, the one
    // of --output when it is a G-code extension, as the file name chosen in the desktop app does.
    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;
    slice_params.config_options.push_back(make_binary_gcode_option(true));

    SECTION("A binary G-code is binary under a name without extension")
    {
        slice_params.config_options.push_back(make_output_filename_format("job.bgcode"));
        slice_params.misc.output = (output_dir / "job").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job"});
        CHECK(is_binary_gcode(output_dir / "job"));
    }

    SECTION("The name format with a binary G-code extension gives a binary G-code")
    {
        slice_params.config_options.push_back(make_output_filename_format("job.bgcode"));
        slice_params.misc.output = output_dir.string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.bgcode"});
        CHECK(is_binary_gcode(output_dir / "job.bgcode"));
    }

    SECTION("--output with a binary G-code extension gives a binary G-code")
    {
        slice_params.config_options.push_back(make_output_filename_format("job.gcode"));
        slice_params.misc.output = (output_dir / "job.bgcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.bgcode"});
        CHECK(is_binary_gcode(output_dir / "job.bgcode"));
    }

    SECTION("--output with a binary G-code extension wins over a name format without extension")
    {
        slice_params.config_options.push_back(make_output_filename_format("job"));
        slice_params.misc.output = (output_dir / "result.bgcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.bgcode"});
        CHECK(is_binary_gcode(output_dir / "result.bgcode"));
    }

    SECTION("--output with an ASCII G-code extension gives an ASCII G-code")
    {
        slice_params.config_options.push_back(make_output_filename_format("job.bgcode"));
        slice_params.misc.output = (output_dir / "result.gcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.gcode"});
        CHECK(is_ascii_gcode(output_dir / "result.gcode"));
    }

    SECTION("The extension of --output decides in any case")
    {
        slice_params.config_options.push_back(make_output_filename_format("job"));

        SECTION("An upper-case binary G-code extension gives a binary G-code")
        {
            slice_params.misc.output = (output_dir / "result.BGCODE").string();
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.BGCODE"});
            CHECK(is_binary_gcode(output_dir / "result.BGCODE"));
        }

        SECTION("An upper-case ASCII G-code extension gives an ASCII G-code")
        {
            slice_params.misc.output = (output_dir / "result.GCODE").string();
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.GCODE"});
            CHECK(is_ascii_gcode(output_dir / "result.GCODE"));
        }
    }

    SECTION("Every bed is encoded by the extension of --output")
    {
        const fs::path project_path =
            write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());

        SECTION("A binary G-code extension gives binary G-code for every bed")
        {
            App::InitParams project_params =
                make_project_slice_params(project_path, output_dir / "print.bgcode");
            project_params.config_options.push_back(make_binary_gcode_option(true));
            REQUIRE(App::CLI::run(project_params) == EXIT_SUCCESS);
            REQUIRE(
                list_file_names(output_dir)
                == std::vector<std::string>{"print_bed1.bgcode", "print_bed2.bgcode"}
            );
            CHECK(is_binary_gcode(output_dir / "print_bed1.bgcode"));
            CHECK(is_binary_gcode(output_dir / "print_bed2.bgcode"));
        }

        SECTION("An ASCII G-code extension gives ASCII G-code for every bed")
        {
            App::InitParams project_params =
                make_project_slice_params(project_path, output_dir / "print.gcode");
            project_params.config_options.push_back(make_binary_gcode_option(true));
            project_params.config_options.push_back(make_output_filename_format("job.bgcode"));
            REQUIRE(App::CLI::run(project_params) == EXIT_SUCCESS);
            REQUIRE(
                list_file_names(output_dir)
                == std::vector<std::string>{"print_bed1.gcode", "print_bed2.gcode"}
            );
            CHECK(is_ascii_gcode(output_dir / "print_bed1.gcode"));
            CHECK(is_ascii_gcode(output_dir / "print_bed2.gcode"));
        }
    }
}

// With binary G-code support, the extension of the name format decides the format (#965): the
// ASCII G-code extension gives ASCII G-code. 2.9.7 wrote binary G-code under .bgcode instead.
TEST_CASE(
    "CLI writes an ASCII G-code by a name format with the ASCII G-code extension",
    "[cli][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;
    slice_params.config_options.push_back(make_binary_gcode_option(true));
    slice_params.config_options.push_back(make_output_filename_format("job.gcode"));
    slice_params.misc.output = output_dir.string();
    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
    CHECK(is_ascii_gcode(output_dir / "job.gcode"));
}

namespace {

/**
 * @brief Returns the objects of @p project ordered by the X position of their first instance, i.e.
 * by their beds, which are laid out along X.
 */
std::vector<Domain::ModelObject*> objects_along_x(Project& project)
{
    std::vector<Domain::ModelObject*> objects = project.model().objects;
    std::ranges::sort(
        objects,
        [](const Domain::ModelObject* a, const Domain::ModelObject* b)
        { return a->instances.front()->get_offset().x() < b->instances.front()->get_offset().x(); }
    );
    return objects;
}

/**
 * @brief Returns the bounding box of a bed of @p project in world coordinates.
 */
Domain::BoundingBox2d world_bed_bounding_box(
    const Project& project,
    const size_t config_container_index,
    const size_t bed_index
)
{
    const Domain::ConfigContainer& config_container =
        *project.config_containers().at(config_container_index);
    const Vec3d offset =
        config_container.bed_instances().at(bed_index)->transformation.get_offset();

    Domain::BoundingBox2d result = config_container.bed().contour_aabb();
    result.min += Vec2d{offset.x(), offset.y()};
    result.max += Vec2d{offset.x(), offset.y()};
    return result;
}

/**
 * @brief Moves @p model_instance so that the center of its bounding box lies at @p center in XY.
 */
void move_instance_center(Domain::ModelInstance& model_instance, const Vec2d& center)
{
    const Domain::BoundingBox3d bounding_box = Biz::Algorithms::ModelObject::
        instance_bounding_box(*model_instance.get_object(), model_instance);
    const Vec3d bounding_box_center = (bounding_box.min + bounding_box.max) / 2.;
    model_instance.set_offset(
        model_instance.get_offset()
        + Vec3d{center.x() - bounding_box_center.x(), center.y() - bounding_box_center.y(), 0.}
    );
}

Project load_project(const fs::path& project_path)
{
    return Biz::FileLoadingLogic::
        load_file_as_project(project_path, Domain::Preset::Bundle{}, nullptr);
}

} // namespace

namespace {

/**
 * @brief Writes a 3MF project of a cube for a printer with the given binary G-code support and the
 * output filename format @p output_filename_format, and returns its path.
 */
fs::path write_cube_project(
    const fs::path& directory,
    const bool binary_gcode_supported,
    const std::string& output_filename_format
)
{
    const fs::path project_path = directory / "cube_project.3mf";

    App::InitParams export_params   = make_params(resolved_profile_sets().front());
    export_params.input.input_files = {write_cube_stl(directory, "cube.stl", 20.).string()};
    export_params.config_options.push_back(make_binary_gcode_option(binary_gcode_supported));
    export_params.config_options.push_back(make_output_filename_format(output_filename_format));
    export_params.action.export_3mf = true;
    export_params.misc.output       = project_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    // The project keeps both settings.
    const Project project = load_project(project_path);
    const Domain::ConfigPack config_pack =
        project.config_containers().front()->build_print_config();
    const Domain::ConfigPackFDM& fdm_config_pack = std::get<Domain::ConfigPackFDM>(config_pack);
    REQUIRE(
        fdm_config_pack.printer.items.opt("binary_gcode").get<bool>() == binary_gcode_supported
    );
    REQUIRE(
        fdm_config_pack.print.items.opt("output_filename_format").get<std::string>()
        == output_filename_format
    );
    return project_path;
}

} // namespace

TEST_CASE(
    "CLI writes an ASCII G-code for a printer without binary G-code support",
    "[cli][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;

    SECTION("--no-binary-gcode wins over the binary G-code extension of the name format")
    {
        slice_params.config_options.push_back(make_binary_gcode_option(false));
        slice_params.config_options.push_back(make_output_filename_format("job.bgcode"));

        SECTION("Under the name given by --output")
        {
            slice_params.misc.output = (output_dir / "a.gcode").string();
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"a.gcode"});
            CHECK(is_ascii_gcode(output_dir / "a.gcode"));
        }

        SECTION("Under the name made from the name format, with the ASCII G-code extension")
        {
            slice_params.misc.output = output_dir.string();
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
            CHECK(is_ascii_gcode(output_dir / "job.gcode"));
        }

        SECTION("Under a name without extension given by --output")
        {
            slice_params.misc.output = (output_dir / "job").string();
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job"});
            CHECK(is_ascii_gcode(output_dir / "job"));
        }
    }

    SECTION("A project of a printer without binary G-code support")
    {
        const fs::path project_path    = write_cube_project(temp_dir.path(), false, "job.bgcode");
        App::InitParams project_params = make_project_slice_params(project_path, output_dir);

        SECTION("Sliced as it is")
        {
            REQUIRE(App::CLI::run(project_params) == EXIT_SUCCESS);
        }

        SECTION("Sliced with --no-binary-gcode")
        {
            project_params.config_options.push_back(make_binary_gcode_option(false));
            REQUIRE(App::CLI::run(project_params) == EXIT_SUCCESS);
        }

        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
        CHECK(is_ascii_gcode(output_dir / "job.gcode"));
    }

    SECTION("A project of a printer with binary G-code support sliced with --no-binary-gcode")
    {
        const fs::path project_path    = write_cube_project(temp_dir.path(), true, "job.bgcode");
        App::InitParams project_params = make_project_slice_params(project_path, output_dir);
        project_params.config_options.push_back(make_binary_gcode_option(false));
        REQUIRE(App::CLI::run(project_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
        CHECK(is_ascii_gcode(output_dir / "job.gcode"));
    }

    SECTION("--output with the ASCII G-code extension")
    {
        slice_params.config_options.push_back(make_binary_gcode_option(false));
        slice_params.config_options.push_back(make_output_filename_format("job.gcode"));
        slice_params.misc.output = (output_dir / "result.gcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.gcode"});
        CHECK(is_ascii_gcode(output_dir / "result.gcode"));
    }

    SECTION("--output with an upper-case ASCII G-code extension")
    {
        slice_params.config_options.push_back(make_binary_gcode_option(false));
        slice_params.config_options.push_back(make_output_filename_format("job.bgcode"));
        slice_params.misc.output = (output_dir / "result.GCODE").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.GCODE"});
        CHECK(is_ascii_gcode(output_dir / "result.GCODE"));
    }
}

TEST_CASE("CLI ignores objects that are not printable", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path two_bed_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    Project project                                 = load_project(two_bed_path);
    const std::vector<Domain::ModelObject*> objects = objects_along_x(project);
    REQUIRE(objects.size() == 2);
    Domain::ModelInstance& second_instance = *objects[1]->instances.front();
    second_instance.printable              = false;

    SECTION("A bed holding only objects that are not printable is empty")
    {
        const fs::path project_path = temp_dir.path() / "disabled_on_bed.3mf";
        store_3mf(project_path.string(), project);

        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("An object that is not printable may lie outside of the beds")
    {
        // Across the right edge of the first bed.
        const Domain::BoundingBox2d first_bed = world_bed_bounding_box(project, 0, 0);
        move_instance_center(
            second_instance,
            Vec2d{first_bed.max.x(), (first_bed.min.y() + first_bed.max.y()) / 2.}
        );
        const fs::path project_path = temp_dir.path() / "disabled_outside.3mf";
        store_3mf(project_path.string(), project);

        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }
}

TEST_CASE("CLI fails only the bed with an object partially outside of it", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path two_bed_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // A copy of the object of the second bed across the right edge of that bed.
    Project project                                 = load_project(two_bed_path);
    const std::vector<Domain::ModelObject*> objects = objects_along_x(project);
    REQUIRE(objects.size() == 2);
    Domain::ModelInstance& straddling_instance =
        *objects[1]->add_instance(*objects[1]->instances.front());
    const Domain::BoundingBox2d second_bed = world_bed_bounding_box(project, 0, 1);
    move_instance_center(
        straddling_instance,
        Vec2d{second_bed.max.x(), (second_bed.min.y() + second_bed.max.y()) / 2.}
    );
    const fs::path project_path = temp_dir.path() / "straddling.3mf";
    store_3mf(project_path.string(), project);

    App::InitParams slice_params =
        make_project_slice_params(project_path, output_dir / "print.gcode");

    SECTION("The other beds are exported")
    {
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print_bed1.gcode"});
    }

    SECTION("A bed that is not selected does not matter")
    {
        slice_params.misc.beds = bed_numbers({1});
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("The selected bed fails")
    {
        slice_params.misc.beds = bed_numbers({2});
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

namespace {

/**
 * @brief Returns the text of the file @p path.
 */
std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/**
 * @brief Writes a project with two printers, each with one bed, from the two-bed project
 * @p two_bed_path. The first printer keeps the first bed, the second printer gets the second one.
 * @param keep_first_bed_object Keep the object of the first bed, otherwise only the bed of the
 * second printer holds an object.
 * @param second_printer_source A project whose printer the second printer gets, otherwise the
 * second printer is a copy of the first one.
 */
fs::path write_two_printer_project(
    const fs::path& two_bed_path,
    const fs::path& project_path,
    const bool keep_first_bed_object,
    const Project* second_printer_source = nullptr
)
{
    Project project = load_project(two_bed_path);
    REQUIRE(project.config_containers().size() == 1);
    Domain::ConfigContainer& first_printer = *project.config_containers().front();
    REQUIRE(first_printer.bed_instances().size() == 2);

    const std::unordered_map<const Domain::Bed*, const Domain::Bed*> bed_translation_table{
        {&first_printer.bed(), &first_printer.bed()}
    };
    std::unordered_map<Domain::ModelInstance*, Domain::ModelInstance*> instance_translation_table;
    for (Domain::ModelObject* model_object : project.model().objects) {
        for (Domain::ModelInstance* model_instance : model_object->instances) {
            instance_translation_table.emplace(model_instance, model_instance);
        }
    }
    std::unique_ptr<Domain::ConfigContainer> second_printer =
        first_printer.copy(bed_translation_table, instance_translation_table);

    first_printer.remove_bed_instance_by_id(first_printer.bed_instances().back()->id().id);
    second_printer->remove_bed_instance_by_id(second_printer->bed_instances().front()->id().id);
    if (second_printer_source != nullptr) {
        const Domain::ConfigContainer& source = *second_printer_source->config_containers().front();
        second_printer->mutable_selected_preset() = source.selected_preset();
        second_printer->project_settings()        = source.project_settings();
        second_printer->virtual_extruders()       = source.virtual_extruders();
    }
    project.config_containers().push_back(std::move(second_printer));

    if (!keep_first_bed_object) {
        REQUIRE(project.model().delete_object(objects_along_x(project).front()));
    }

    store_3mf(project_path.string(), project);
    return project_path;
}

} // namespace

TEST_CASE("CLI slices the beds of a project with several printers", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path two_bed_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    SECTION("The bed of the second printer is exported")
    {
        const fs::path project_path =
            write_two_printer_project(two_bed_path, temp_dir.path() / "second_printer.3mf", false);
        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("Objects on the beds of two printers of one printer preset are exported")
    {
        // Both printers have the printer preset name of the profile set.
        const std::string printer_name = resolved_profile_sets().front().printer_profile_name;
        REQUIRE(printer_name.find_first_of("<>:\"/\\|?*,") == std::string::npos);
        const fs::path project_path =
            write_two_printer_project(two_bed_path, temp_dir.path() / "two_printers.3mf", true);
        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);

        std::vector<std::string> expected_names{
            "print_" + printer_name + "_bed1.gcode",
            "print_" + printer_name + "_2_bed1.gcode"
        };
        std::ranges::sort(expected_names);
        CHECK(list_file_names(output_dir) == expected_names);
    }
}

TEST_CASE("CLI centers the objects of a bed in the coordinates of that bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // Three objects on three beds.
    const fs::path three_bed_path   = temp_dir.path() / "three_beds.3mf";
    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = write_boxes_for_two_beds(temp_dir.path(), profile_set);
    export_params.input.input_files.push_back(export_params.input.input_files.front());
    export_params.transform.merge   = true;
    export_params.action.export_3mf = true;
    export_params.misc.output       = three_bed_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    Project project = load_project(three_bed_path);
    REQUIRE(project.config_containers().front()->bed_instances().size() == 3);
    const std::vector<Domain::ModelObject*> objects = objects_along_x(project);
    REQUIRE(objects.size() == 3);

    SECTION("The leading empty bed stays empty")
    {
        REQUIRE(project.model().delete_object(objects[0]));
        const fs::path project_path = temp_dir.path() / "empty_first_bed.3mf";
        store_3mf(project_path.string(), project);

        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        slice_params.transform.center = (bed.min + bed.max) / 2.;

        SECTION("Every occupied bed is exported under its number")
        {
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            CHECK(
                list_file_names(output_dir)
                == std::vector<std::string>{"print_bed2.gcode", "print_bed3.gcode"}
            );
        }

        SECTION("The last bed keeps its objects")
        {
            slice_params.misc.beds = bed_numbers({3});
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
        }
    }

    SECTION("A single occupied second bed keeps its objects")
    {
        REQUIRE(project.model().delete_object(objects[0]));
        REQUIRE(project.model().delete_object(objects[2]));
        const fs::path project_path = temp_dir.path() / "second_bed_only.3mf";
        store_3mf(project_path.string(), project);

        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        slice_params.transform.center = (bed.min + bed.max) / 2.;
        slice_params.misc.beds        = bed_numbers({2});
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }
}

TEST_CASE("CLI centers the printable objects only", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const Vec2d bed_center            = (bed.min + bed.max) / 2.;
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const fs::path cube_path        = temp_dir.path() / "cube.3mf";
    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    export_params.action.export_3mf = true;
    export_params.misc.output       = cube_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    // A copy that is not printable, far to the left of the bed.
    Project project = load_project(cube_path);
    REQUIRE(project.model().objects.size() == 1);
    Domain::ModelObject& cube = *project.model().objects.front();
    move_instance_center(*cube.instances.front(), bed_center);
    Domain::ModelInstance& disabled_copy = *cube.add_instance(*cube.instances.front());
    disabled_copy.printable              = false;
    move_instance_center(
        disabled_copy,
        Vec2d{bed.min.x() - 2. * (bed.max.x() - bed.min.x()), bed_center.y()}
    );
    const fs::path project_path = temp_dir.path() / "disabled_copy.3mf";
    store_3mf(project_path.string(), project);

    App::InitParams slice_params =
        make_project_slice_params(project_path, output_dir / "print.gcode");
    slice_params.transform.center = bed_center;

    SECTION("After arranging")
    {
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("Without arranging")
    {
        slice_params.transform.dont_arrange = true;
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }
}

#ifndef _WIN32
namespace {

/**
 * @brief Sets the file mode creation mask of the process for the scope.
 */
class ScopedUmask final
{
public:
    explicit ScopedUmask(const mode_t mask) : m_previous(::umask(mask)) {}

    ~ScopedUmask()
    {
        ::umask(m_previous);
    }

    ScopedUmask(const ScopedUmask&)            = delete;
    ScopedUmask& operator=(const ScopedUmask&) = delete;
    ScopedUmask(ScopedUmask&&)                 = delete;
    ScopedUmask& operator=(ScopedUmask&&)      = delete;

private:
    mode_t m_previous;
};

/**
 * @brief Returns the permission bits of the file at @p path.
 */
mode_t file_permissions(const fs::path& path)
{
    struct stat status{};
    REQUIRE(::stat(path.c_str(), &status) == 0);
    return status.st_mode & 07777;
}

} // namespace

TEST_CASE("CLI writers create their output files as without the output check", "[cli][timeout]")
{
    // The output files are compared before any of them is written. Their writers must still create
    // them as they would without the comparison: with a umask removing the write permission, a
    // writer creates a read-only file and writes into it through the descriptor it created it with.
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);

    const auto make_export_params = [&cube_stl_path](const TestProfileSet& profile_set)
    {
        App::InitParams params = make_params(profile_set);
        params.input.input_files.push_back(cube_stl_path.string());
        return params;
    };

    App::InitParams params = make_export_params(resolved_profile_sets().front());
    // The model writers create the file at its name, their file keeps the mode they create it with.
    bool direct_writer = true;

    SECTION("STL")
    {
        params.action.export_stl = true;
    }

    SECTION("OBJ")
    {
        params.action.export_obj = true;
    }

    SECTION("3MF")
    {
        params.action.export_3mf = true;
    }

    // The slicing results are written into a temporary file and moved into place.
    SECTION("G-code")
    {
        params.action.export_gcode = true;
        direct_writer              = false;
    }

    SECTION("SLA archive")
    {
        params                   = make_export_params(resolved_sla_profile_sets().front());
        params.action.export_sla = true;
        direct_writer            = false;
    }

    params.misc.output = output_dir.string();
    {
        const ScopedUmask umask(0222);
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    }
    const std::vector<std::string> file_names = list_file_names(output_dir);
    REQUIRE(file_names.size() == 1);
    const fs::path output_path = output_dir / file_names.front();
    CHECK(fs::file_size(output_path) > 0);
    if (direct_writer) {
        CHECK(file_permissions(output_path) == 0444);
    }
}

TEST_CASE("CLI writers keep the mode of an existing output file", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const fs::path output_path = output_dir / "cube.stl";
    boost::nowide::ofstream(output_path.string()).close();
    fs::permissions(output_path, fs::owner_read | fs::owner_write);

    App::InitParams params = make_params(resolved_profile_sets().front());
    params.input.input_files.push_back(write_cube_stl(temp_dir.path(), "cube.stl", 20.).string());
    params.action.export_stl = true;
    params.misc.output       = output_path.string();
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);

    CHECK(fs::file_size(output_path) > 0);
    CHECK(file_permissions(output_path) == 0600);
}

TEST_CASE(
    "CLI replaces a symbolic link into a directory it cannot search by the G-code",
    "[cli][timeout]"
)
{
    if (::geteuid() == 0) {
        SKIP("The search permission does not apply to the superuser");
    }
    const ScopedTempDir temp_dir;
    const fs::path output_dir  = temp_dir.path() / "out";
    const fs::path retired_dir = temp_dir.path() / "retired";
    fs::create_directories(output_dir);
    fs::create_directories(retired_dir);
    // The link names the result of an earlier export in a directory the user cannot search.
    fs::create_symlink("../retired/job.gcode", output_dir / "job.gcode");
    fs::permissions(retired_dir, fs::owner_read | fs::owner_write);

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;
    slice_params.config_options.push_back(make_output_filename_format("job.gcode"));
    slice_params.misc.output = output_dir.string();

    const int exit_code = App::CLI::run(slice_params);
    fs::permissions(retired_dir, fs::owner_all);
    REQUIRE(exit_code == EXIT_SUCCESS);
    CHECK_FALSE(fs::is_symlink(output_dir / "job.gcode"));
    CHECK(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
    CHECK(fs::file_size(output_dir / "job.gcode") > 0);
    CHECK(fs::is_empty(retired_dir));
}
#endif

namespace {

/**
 * @brief Returns a one-bed project of the printer of @p profile_set.
 */
Project load_profile_project(const TestProfileSet& profile_set)
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 10.);
    const fs::path project_path  = temp_dir.path() / "cube.3mf";

    App::InitParams export_params = make_params(profile_set);
    export_params.input.input_files.push_back(cube_stl_path.string());
    export_params.action.export_3mf = true;
    export_params.misc.output       = project_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
    return load_project(project_path);
}

/**
 * @brief Returns the printer model of the first printer of @p project.
 */
std::string printer_model(const Project& project)
{
    const Domain::ConfigPack config_pack =
        project.config_containers().front()->build_print_config();
    return std::get<Domain::ConfigPackFDM>(config_pack)
        .printer.items.opt("printer_model")
        .get<std::string>();
}

/**
 * @brief Two printers of different printer models with beds of the same size, single material.
 */
struct TwoPrinters
{
    const TestProfileSet* first{nullptr};
    const TestProfileSet* second{nullptr};
};

const TwoPrinters& two_printers()
{
    static const TwoPrinters result = []()
    {
        const auto is_single_material = [](const Project& project)
        {
            return project.config_containers()
                       .front()
                       ->selected_preset()
                       .hw_config.material_slot_count()
                == 1;
        };

        std::vector<const TestProfileSet*> candidates;
        for (const TestProfileSet& profile_set : resolved_profile_sets()) {
            if (profile_set.tool_count == 1) {
                candidates.push_back(&profile_set);
            }
        }

        // The projects of the candidates, loaded when first needed, nothing for a candidate with
        // several materials.
        std::vector<std::optional<std::optional<Project>>> projects(candidates.size());
        const auto project = [&](const std::size_t index) -> const std::optional<Project>&
        {
            std::optional<std::optional<Project>>& loaded = projects[index];
            if (!loaded.has_value()) {
                Project candidate_project = load_profile_project(*candidates[index]);
                loaded.emplace();
                if (is_single_material(candidate_project)) {
                    loaded->emplace(std::move(candidate_project));
                }
            }
            return loaded.value();
        };

        // The first pair in the order of the profile sets, among all pairs.
        TwoPrinters printers;
        for (std::size_t first = 0; first < candidates.size(); ++first) {
            if (!project(first).has_value()) {
                continue;
            }
            const Domain::BoundingBox2d first_bed =
                project(first)->config_containers().front()->bed().contour_aabb();
            for (std::size_t second = first + 1; second < candidates.size(); ++second) {
                if (!project(second).has_value()) {
                    continue;
                }
                const Domain::BoundingBox2d bed =
                    project(second)->config_containers().front()->bed().contour_aabb();
                if (candidates[second]->printer_profile_name
                        != candidates[first]->printer_profile_name
                    && printer_model(*project(second)) != printer_model(*project(first))
                    && bed.min == first_bed.min
                    && bed.max == first_bed.max)
                {
                    printers.first  = candidates[first];
                    printers.second = candidates[second];
                    return printers;
                }
            }
        }
        return printers;
    }();
    REQUIRE(result.first != nullptr);
    REQUIRE(result.second != nullptr);
    // The names are used in file names as they are.
    for (const TestProfileSet* profile_set : {result.first, result.second}) {
        REQUIRE(
            profile_set->printer_profile_name.find_first_of("<>:\"/\\|?*,") == std::string::npos
        );
    }
    return result;
}

/**
 * @brief A project with the two_printers(), each holding an object on its bed 1.
 */
struct TwoPrinterProject
{
    fs::path path;
    std::string first_name;
    std::string second_name;
    std::string first_model;
    std::string second_model;
};

/**
 * @brief Writes a TwoPrinterProject into @p directory.
 * @param keep_first_bed_object Keep the object of the first printer, otherwise only the second
 * printer holds an object.
 */
TwoPrinterProject
write_two_printers_project(const fs::path& directory, const bool keep_first_bed_object = true)
{
    const TwoPrinters& printers  = two_printers();
    const Project second_project = load_profile_project(*printers.second);
    const fs::path two_bed_path  = write_two_bed_project(directory, *printers.first);
    TwoPrinterProject result;
    result.path = write_two_printer_project(
        two_bed_path,
        directory / "two_printers.3mf",
        keep_first_bed_object,
        &second_project
    );
    result.first_name   = printers.first->printer_profile_name;
    result.second_name  = printers.second->printer_profile_name;
    result.first_model  = printer_model(load_profile_project(*printers.first));
    result.second_model = printer_model(second_project);
    return result;
}

/**
 * @brief Returns the start G-code, an option of the printer, given on the command line as
 * @p value, which may start with a printer name.
 */
App::ConfigOptionValue make_start_gcode(const std::string& value)
{
    return make_string_option("start_gcode", value);
}

/**
 * @brief Returns the value of the string option @p key of the printer or print settings of the
 * FFF printer @p index of @p project.
 */
std::string fff_option(const Project& project, const std::size_t index, const std::string& key)
{
    const Domain::ConfigPack config_pack = project.config_containers()[index]->build_print_config();
    const Domain::ConfigPackFDM& fdm_config_pack = std::get<Domain::ConfigPackFDM>(config_pack);
    if (const Domain::ConfigItem* item = fdm_config_pack.printer.items.find(key)) {
        return item->get<std::string>();
    }
    return fdm_config_pack.print.items.opt(key).get<std::string>();
}

/**
 * @brief Returns @p names sorted, as list_file_names() lists them.
 */
std::vector<std::string> sorted(std::vector<std::string> names)
{
    std::ranges::sort(names);
    return names;
}

/**
 * @brief Tells whether the G-code @p path was sliced for the printer model @p model.
 */
bool is_sliced_for(const fs::path& path, const std::string& model)
{
    return read_file(path).find("\n; printer_model = " + model + "\n") != std::string::npos;
}

} // namespace

TEST_CASE("CLI names the beds of several printers by the printer and the bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
    const fs::path output_dir       = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const fs::path first_path  = output_dir / ("print_" + project.first_name + "_bed1.gcode");
    const fs::path second_path = output_dir / ("print_" + project.second_name + "_bed1.gcode");

    SECTION("Each file gets the printer name and the bed number of that printer")
    {
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted({first_path.filename().string(), second_path.filename().string()})
        );
        // Each bed is sliced with the configuration of its printer.
        CHECK(is_sliced_for(first_path, project.first_model));
        CHECK(is_sliced_for(second_path, project.second_model));
    }
}

TEST_CASE("CLI names the beds of several printers by the output filename format", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
    const fs::path output_dir       = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params = make_project_slice_params(project.path, output_dir);

    SECTION("A format with the printer name and the bed number gets no suffix")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("{printer_name}-{bed_number}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted({project.first_name + "-1.gcode", project.second_name + "-1.gcode"})
        );
    }

    SECTION("A format with the bed number only gets the printer name")
    {
        slice_params.config_options.push_back(
            make_output_filename_format("part{bed_number}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted(
                {"part1_" + project.first_name + ".gcode",
                 "part1_" + project.second_name + ".gcode"}
            )
        );
    }

    SECTION("A format with the printer name only gets the bed number")
    {
        slice_params.config_options.push_back(make_output_filename_format("{printer_name}.gcode"));
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted({project.first_name + "_bed1.gcode", project.second_name + "_bed1.gcode"})
        );
    }

    SECTION("Names that collide are an error before slicing")
    {
        // Reads both placeholders, but makes the same name for both printers.
        slice_params.config_options.push_back(make_output_filename_format(
            "{if printer_name == \"\"}none{else}part{endif}{bed_number}.gcode"
        ));
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI selects the beds of several printers by --bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
    const fs::path output_dir       = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params =
        make_project_slice_params(project.path, output_dir / "print.gcode");

    SECTION("A single bed given by the printer name is exported exactly into --output")
    {
        slice_params.misc.beds = {{.printer_name = project.second_name, .bed_number = 1}};
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
        CHECK(is_sliced_for(output_dir / "print.gcode", project.second_model));
    }

    SECTION("Several beds given by the printer names get the printer name and the bed number")
    {
        slice_params.misc.beds = {
            {.printer_name = project.second_name, .bed_number = 1},
            {.printer_name = project.first_name, .bed_number = 1},
            {.printer_name = project.second_name, .bed_number = 1}
        };
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted(
                {"print_" + project.first_name + "_bed1.gcode",
                 "print_" + project.second_name + "_bed1.gcode"}
            )
        );
    }

    SECTION("A bed number without a printer name is an error")
    {
        slice_params.misc.beds = bed_numbers({1});
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("An unknown printer name is an error")
    {
        slice_params.misc.beds = {{.printer_name = "No such printer", .bed_number = 1}};
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("A bed that the printer does not have is an error")
    {
        slice_params.misc.beds = {{.printer_name = project.first_name, .bed_number = 2}};
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI selects the beds of a printer by --bed", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    SECTION("The names in output file names select printers sharing a name")
    {
        const fs::path two_bed_path =
            write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
        const fs::path project_path =
            write_two_printer_project(two_bed_path, temp_dir.path() / "twins.3mf", true);
        const std::string name = resolved_profile_sets().front().printer_profile_name;

        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        slice_params.misc.beds = {
            {.printer_name = name + "_2", .bed_number = 1},
            {.printer_name = name, .bed_number = 1}
        };
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted({"print_" + name + "_bed1.gcode", "print_" + name + "_2_bed1.gcode"})
        );
    }

    SECTION("A single printer holding objects is selected without its name")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        slice_params.misc.beds = bed_numbers({1});
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
        CHECK(is_sliced_for(output_dir / "print.gcode", project.second_model));
    }
}

TEST_CASE(
    "CLI applies the output filename format given on the command line to every printer",
    "[cli][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    SECTION("To a printer that is not the first one")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        App::InitParams slice_params    = make_project_slice_params(project.path, output_dir);
        slice_params.config_options.push_back(make_output_filename_format("part.gcode"));
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"part.gcode"});
    }

    SECTION("The other options change the printer holding objects only")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        const std::string first_start_gcode =
            fff_option(load_project(project.path), 0, "start_gcode");
        const std::string start_gcode = "; start of the printer holding objects\n";
        REQUIRE(first_start_gcode != start_gcode);

        const fs::path copy_path = output_dir / "copy.3mf";
        App::InitParams export_params;
        export_params.input.input_files.push_back(project.path.string());
        export_params.action.export_3mf = true;
        export_params.misc.output       = copy_path.string();
        export_params.config_options.push_back(make_output_filename_format("part.gcode"));
        export_params.config_options.push_back(make_start_gcode(start_gcode));
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        const Project copy = load_project(copy_path);
        REQUIRE(copy.config_containers().size() == 2);
        CHECK(fff_option(copy, 0, "output_filename_format") == "part.gcode");
        CHECK(fff_option(copy, 1, "output_filename_format") == "part.gcode");
        CHECK(fff_option(copy, 1, "start_gcode") == start_gcode);
        // The other printer keeps its own start G-code of the project.
        CHECK(fff_option(copy, 0, "start_gcode") == first_start_gcode);
    }

    SECTION("To all printers holding objects")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params    = make_project_slice_params(project.path, output_dir);
        slice_params.config_options.push_back(make_output_filename_format("part.gcode"));
        const std::string start_gcode = "; start of the first printer\n";
        slice_params.config_options.push_back(
            make_start_gcode(project.first_name + ":" + start_gcode)
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        const fs::path first_path  = output_dir / ("part_" + project.first_name + "_bed1.gcode");
        const fs::path second_path = output_dir / ("part_" + project.second_name + "_bed1.gcode");
        CHECK(
            list_file_names(output_dir)
            == sorted({first_path.filename().string(), second_path.filename().string()})
        );
        // The start G-code given on the command line is the one of the printer it names only.
        CHECK(read_file(first_path).find(start_gcode) != std::string::npos);
        CHECK(read_file(second_path).find(start_gcode) == std::string::npos);
    }
}

namespace {

/**
 * @brief Writes a project with an FFF printer and an SLA printer, each holding an object on its
 * bed 1, into @p directory.
 * @param fff_first The FFF printer is the first one, otherwise the SLA printer is.
 */
fs::path write_fff_and_sla_project(const fs::path& directory, const bool fff_first)
{
    const Project fff_project = load_profile_project(resolved_profile_sets().front());
    // The objects fit the bed of the SLA printer, which is smaller. The bed of the FFF printer
    // takes the place of the second bed of the SLA printer, where it overlaps no other bed.
    const fs::path two_bed_path =
        write_two_bed_project(directory, resolved_sla_profile_sets().front());
    const fs::path project_path =
        write_two_printer_project(two_bed_path, directory / "fff_and_sla.3mf", true, &fff_project);
    if (fff_first) {
        Project project = load_project(project_path);
        std::swap(project.config_containers()[0], project.config_containers()[1]);
        store_3mf(project_path.string(), project);
    }

    const Project project = load_project(project_path);
    REQUIRE(project.config_containers().size() == 2);
    CHECK(
        project.config_containers()[fff_first ? 0 : 1]->print_technology()
        == Domain::PrinterTechnology::FFF
    );
    CHECK(
        project.config_containers()[fff_first ? 1 : 0]->print_technology()
        == Domain::PrinterTechnology::SLA
    );
    return project_path;
}

} // namespace

TEST_CASE("CLI checks the printer technology of the beds of every printer", "[cli][sla][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const std::string fff_name = resolved_profile_sets().front().printer_profile_name;
    const std::string sla_name = resolved_sla_profile_sets().front().printer_profile_name;

    SECTION("G-code of an FFF printer first and an SLA printer")
    {
        const fs::path project_path = write_fff_and_sla_project(temp_dir.path(), true);
        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());

        slice_params.misc.beds = {{.printer_name = fff_name, .bed_number = 1}};
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("SLA archives of an SLA printer first and an FFF printer")
    {
        const fs::path project_path = write_fff_and_sla_project(temp_dir.path(), false);
        App::InitParams slice_params;
        slice_params.input.input_files.push_back(project_path.string());
        slice_params.action.export_sla = true;
        slice_params.misc.output       = (output_dir / "print.sl1").string();
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());

        slice_params.misc.beds = {{.printer_name = sla_name, .bed_number = 1}};
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.sl1"});
    }
}

namespace {

/**
 * @brief Adds a value of --printer-profile.
 */
void add_printer_profile(App::InitParams& params, const std::string& value)
{
    params.input.printer_profile_presets.push_back(value);
}

/**
 * @brief Adds a value of --print-profile.
 */
void add_print_profile(App::InitParams& params, const std::string& value)
{
    params.input.print_profile_presets.push_back(value);
}

/**
 * @brief Adds a value of --material-profile.
 */
void add_material_profile(App::InitParams& params, const std::string& value)
{
    params.input.material_profile_presets.push_back(value);
}

/**
 * @brief Adds the profiles of @p profile_set, given for the printer @p printer_name, or without a
 * printer name.
 */
void add_profiles(
    App::InitParams& params,
    const std::optional<std::string>& printer_name,
    const TestProfileSet& profile_set
)
{
    const std::string prefix = printer_name.has_value() ? printer_name.value() + ":" : "";
    add_printer_profile(params, prefix + profile_set.printer_profile_name);
    add_print_profile(params, prefix + profile_set.print_profile_name);
    add_material_profile(params, prefix + profile_set.material_profile_name);
}

/**
 * @brief Makes the objects on the beds of the printers @p printer_indices of the
 * TwoPrinterProject @p project_path not printable: the printers then hold no objects.
 */
void empty_printers(
    const fs::path& project_path,
    const std::initializer_list<std::size_t> printer_indices
)
{
    Project project                                 = load_project(project_path);
    const std::vector<Domain::ModelObject*> objects = objects_along_x(project);
    REQUIRE(objects.size() == 2);
    for (const std::size_t index : printer_indices) {
        for (Domain::ModelInstance* model_instance : objects.at(index)->instances) {
            model_instance->printable = false;
        }
    }
    store_3mf(project_path.string(), project);
}

/**
 * @brief Makes the object on the bed of the first printer of the TwoPrinterProject
 * @p project_path three times higher than the object of the second printer.
 */
void raise_first_printer_object(const fs::path& project_path)
{
    Project project                                 = load_project(project_path);
    const std::vector<Domain::ModelObject*> objects = objects_along_x(project);
    REQUIRE(objects.size() == 2);
    Domain::ModelInstance& model_instance = *objects.front()->instances.front();
    model_instance.set_scaling_factor(Vec3d{1., 1., 3.});
    const Domain::BoundingBox3d bounding_box = Biz::Algorithms::ModelObject::
        instance_bounding_box(*model_instance.get_object(), model_instance);
    model_instance.set_offset(model_instance.get_offset() - Vec3d{0., 0., bounding_box.min.z()});
    store_3mf(project_path.string(), project);
}

/**
 * @brief Returns the height of the highest layer of the G-code @p path.
 */
double max_layer_z(const fs::path& path)
{
    std::istringstream gcode(read_file(path));
    double result = 0.;
    for (std::string line; std::getline(gcode, line);) {
        if (line.starts_with(";Z:")) {
            result = std::max(result, std::stod(line.substr(3)));
        }
    }
    return result;
}

/**
 * @brief Removes the configuration of the second printer of the TwoPrinterProject
 * @p project_path: the file still declares two printers, but does not load as a project.
 */
void remove_second_printer_configuration(const fs::path& project_path)
{
    using Biz::Algorithms::ZipArchive;
    std::vector<std::pair<std::string, std::string>> entries;
    {
        const ZipArchive archive = ZipArchive::open(project_path.string(), ZipArchive::Mode::Read);
        REQUIRE(archive.is_open());
        for (int index = 0; index < archive.get_num_files(); ++index) {
            std::string name;
            REQUIRE(archive.get_filename(index, name));
            std::optional<std::string> content = read_zip_entry(project_path, name);
            REQUIRE(content.has_value());
            entries.emplace_back(std::move(name), std::move(content.value()));
        }
    }

    const std::string key   = "\"configuration\"";
    const auto project_json = std::ranges::find(
        entries,
        "Metadata/PrusaSlicer3_project.json",
        [](const auto& entry) { return entry.first; }
    );
    REQUIRE(project_json != entries.end());
    std::string& content         = project_json->second;
    const std::size_t first_key  = content.find(key);
    const std::size_t second_key = content.find(key, first_key + key.size());
    REQUIRE(first_key != std::string::npos);
    REQUIRE(second_key != std::string::npos);
    REQUIRE(content.find(key, second_key + key.size()) == std::string::npos);
    content.replace(second_key, key.size(), "\"no_configuration\"");

    ZipArchive archive = ZipArchive::open(project_path.string(), ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    for (const auto& [name, entry_content] : entries) {
        REQUIRE(archive.add_entry(name, entry_content.data(), entry_content.size()));
    }
    REQUIRE(archive.close());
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

// --output naming a binary G-code for a printer without binary G-code support is an error, raised
// before any output file is written (#965). The desktop app asks whether to save ASCII G-code
// instead; 2.9.7 wrote ASCII G-code under the binary G-code extension.
TEST_CASE(
    "CLI refuses --output with a binary G-code extension for a printer without binary G-code "
    "support",
    "[cli][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    SECTION("One bed")
    {
        App::InitParams slice_params   = make_params(resolved_profile_sets().front());
        slice_params.input.input_files = {
            write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()
        };
        slice_params.action.export_gcode = true;
        slice_params.config_options.push_back(make_binary_gcode_option(false));
        slice_params.config_options.push_back(make_output_filename_format("job.gcode"));
        const fs::path output_path = output_dir / "result.BGCODE";
        slice_params.misc.output   = output_path.string();
        const ErrorOutput errors;
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        INFO(errors.text());
        CHECK(
            errors.text().find("The output file " + output_path.string() + " is a binary G-code")
            != std::string::npos
        );
        CHECK(errors.text().find("does not support binary G-code") != std::string::npos);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("Several beds")
    {
        const fs::path project_path =
            write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
        App::InitParams slice_params =
            make_project_slice_params(project_path, output_dir / "print.bgcode");
        slice_params.config_options.push_back(make_binary_gcode_option(false));
        const ErrorOutput errors;
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        INFO(errors.text());
        CHECK(errors.text().find("does not support binary G-code") != std::string::npos);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI selects the profiles of the printers of a project by name", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const TwoPrinters& printers = two_printers();

    SECTION("Profiles without a printer name are refused when several printers hold objects")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        add_profiles(slice_params, std::nullopt, *printers.first);
        const ErrorOutput errors;
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());

        const std::string error = errors.text();
        INFO(error);
        CHECK(
            error.find(
                "The project has objects on the beds of several printers ("
                + project.first_name
                + ", "
                + project.second_name
                + ")"
            )
            != std::string::npos
        );
        CHECK(
            error.find("Give the printer of every profile as <printer name>:<profile>, e.g. ")
            != std::string::npos
        );
        CHECK(error.find(project.first_name + ":") != std::string::npos);
    }

    SECTION("Profiles given for one printer change that printer only")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        add_profiles(slice_params, project.first_name, *printers.second);
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);

        // Both printers are now printers of the second printer preset.
        const fs::path first_path = output_dir / ("print_" + project.second_name + "_bed1.gcode");
        const fs::path second_path =
            output_dir / ("print_" + project.second_name + "_2_bed1.gcode");
        CHECK(
            list_file_names(output_dir)
            == sorted({first_path.filename().string(), second_path.filename().string()})
        );
        CHECK(is_sliced_for(first_path, project.second_model));
        CHECK(is_sliced_for(second_path, project.second_model));
    }

    SECTION("Profiles given for every printer")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        // The printers swap their printer presets.
        add_profiles(slice_params, project.first_name, *printers.second);
        add_profiles(slice_params, project.second_name, *printers.first);
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);

        const fs::path first_path  = output_dir / ("print_" + project.second_name + "_bed1.gcode");
        const fs::path second_path = output_dir / ("print_" + project.first_name + "_bed1.gcode");
        CHECK(
            list_file_names(output_dir)
            == sorted({first_path.filename().string(), second_path.filename().string()})
        );
        CHECK(is_sliced_for(first_path, project.second_model));
        CHECK(is_sliced_for(second_path, project.first_model));
    }

    SECTION("--bed names the printers as the input project does")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        // The object of the first printer is told apart by its height.
        raise_first_printer_object(project.path);
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        // The printers swap their printer presets, the first printer is still selected by its
        // name in the input project.
        add_profiles(slice_params, project.first_name, *printers.second);
        add_profiles(slice_params, project.second_name, *printers.first);
        slice_params.misc.beds = {{.printer_name = project.first_name, .bed_number = 1}};
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);

        const fs::path path = output_dir / "print.gcode";
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
        CHECK(is_sliced_for(path, project.second_model));
        CHECK(max_layer_z(path) > 4.);
    }

    SECTION("The project keeps its printers")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        const fs::path copy_path        = output_dir / "copy.3mf";
        App::InitParams export_params;
        export_params.input.input_files.push_back(project.path.string());
        export_params.action.export_3mf = true;
        export_params.misc.output       = copy_path.string();
        add_profiles(export_params, project.second_name, *printers.first);
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        const Project copy = load_project(copy_path);
        REQUIRE(copy.config_containers().size() == 2);
        CHECK(printer_model(copy) == project.first_model);
        CHECK(
            copy.config_containers()[1]->selected_preset().hw_config.name
            == printers.first->printer_profile_name
        );
    }

    SECTION("A single printer holding objects takes profiles without its name or with it")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        for (const std::optional<std::string>& printer_name :
             {std::optional<std::string>{}, std::optional<std::string>{project.second_name}})
        {
            INFO(printer_name.value_or("no printer name"));
            fs::remove_all(output_dir);
            fs::create_directories(output_dir);
            App::InitParams slice_params =
                make_project_slice_params(project.path, output_dir / "print.gcode");
            add_profiles(slice_params, printer_name, *printers.first);
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
            CHECK(is_sliced_for(output_dir / "print.gcode", project.first_model));
        }
    }

    SECTION("Profiles for a printer holding no objects change that printer")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        empty_printers(project.path, {1});
        const fs::path copy_path = output_dir / "copy.3mf";
        App::InitParams export_params;
        export_params.input.input_files.push_back(project.path.string());
        export_params.action.export_3mf = true;
        export_params.misc.output       = copy_path.string();
        add_profiles(export_params, project.second_name, *printers.first);
        const ErrorOutput errors;
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        // The printer holding the objects gets no profile: a warning for every option (#585).
        const std::string warnings = errors.text();
        INFO(warnings);
        for (const std::string option :
             {"--printer-profile", "--print-profile", "--material-profile"})
        {
            CHECK(
                warnings.find("Warning: " + option + " \"" + project.second_name + ":")
                != std::string::npos
            );
        }
        CHECK(
            warnings.find(
                "The value is for the printer "
                + project.second_name
                + ", which holds no objects, and the printer "
                + project.first_name
                + " holding the objects gets no value of --print-profile."
            )
            != std::string::npos
        );

        const Project copy = load_project(copy_path);
        REQUIRE(copy.config_containers().size() == 2);
        CHECK(
            copy.config_containers()[0]->selected_preset().hw_config.name
            == printers.first->printer_profile_name
        );
        CHECK(
            copy.config_containers()[1]->selected_preset().hw_config.name
            == printers.first->printer_profile_name
        );
    }

    SECTION("Profiles for every printer when no printer holds objects")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        empty_printers(project.path, {0, 1});
        const fs::path copy_path = output_dir / "copy.3mf";
        App::InitParams export_params;
        export_params.input.input_files.push_back(project.path.string());
        export_params.action.export_3mf = true;
        export_params.misc.output       = copy_path.string();
        // The printers swap their printer presets.
        add_profiles(export_params, project.first_name, *printers.second);
        add_profiles(export_params, project.second_name, *printers.first);
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        const Project copy = load_project(copy_path);
        REQUIRE(copy.config_containers().size() == 2);
        CHECK(
            copy.config_containers()[0]->selected_preset().hw_config.name
            == printers.second->printer_profile_name
        );
        CHECK(
            copy.config_containers()[1]->selected_preset().hw_config.name
            == printers.first->printer_profile_name
        );
    }

    SECTION("A project of several printers that does not load as a project is refused")
    {
        // Loading only its geometry would drop the printers.
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        remove_second_printer_configuration(project.path);
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        add_profiles(slice_params, project.first_name, *printers.first);
        const ErrorOutput errors;
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
        INFO(errors.text());
        CHECK(errors.text().find("The configuration is missing") != std::string::npos);
    }

    SECTION("A project with one printer takes profiles with its name")
    {
        // A project of one bed: the objects of further beds are lost when profiles are given for
        // a project of one printer, see #480.
        const fs::path project_path   = temp_dir.path() / "cube.3mf";
        App::InitParams export_params = make_params(*printers.first);
        export_params.input.input_files.push_back(
            write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()
        );
        export_params.action.export_3mf = true;
        export_params.misc.output       = project_path.string();
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        // --bed names the printer as the profile values do, or as it is after the profiles.
        for (const std::optional<std::string>& bed_printer_name :
             {std::optional<std::string>{},
              std::optional<std::string>{printers.first->printer_profile_name},
              std::optional<std::string>{printers.second->printer_profile_name}})
        {
            INFO(bed_printer_name.value_or("no --bed"));
            fs::remove_all(output_dir);
            fs::create_directories(output_dir);
            App::InitParams slice_params =
                make_project_slice_params(project_path, output_dir / "print.gcode");
            add_profiles(slice_params, printers.first->printer_profile_name, *printers.second);
            if (bed_printer_name.has_value()) {
                slice_params.misc.beds = {
                    {.printer_name = bed_printer_name.value(), .bed_number = 1}
                };
            }
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
            CHECK(is_sliced_for(
                output_dir / "print.gcode",
                printer_model(load_profile_project(*printers.second))
            ));
        }
    }

    SECTION("A project with one printer is named as loading it names the printer")
    {
        // The printer stored in the project has another name than the installed printer of the
        // same values, which loading the project selects.
        const fs::path project_path   = temp_dir.path() / "renamed.3mf";
        App::InitParams export_params = make_params(*printers.first);
        export_params.input.input_files.push_back(
            write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()
        );
        export_params.action.export_3mf = true;
        export_params.misc.output       = project_path.string();
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
        {
            Project project = load_project(project_path);
            REQUIRE(project.config_containers().size() == 1);
            project.config_containers().front()->mutable_selected_preset().hw_config.name =
                "Renamed printer";
            store_3mf(project_path.string(), project);
        }

        // The profile values and --bed name the printer by the name of the installed printer.
        for (const std::optional<std::string>& bed_printer_name :
             {std::optional<std::string>{},
              std::optional<std::string>{printers.first->printer_profile_name}})
        {
            INFO(bed_printer_name.value_or("no --bed"));
            fs::remove_all(output_dir);
            fs::create_directories(output_dir);
            App::InitParams slice_params =
                make_project_slice_params(project_path, output_dir / "print.gcode");
            add_profiles(slice_params, printers.first->printer_profile_name, *printers.second);
            if (bed_printer_name.has_value()) {
                slice_params.misc.beds = {
                    {.printer_name = bed_printer_name.value(), .bed_number = 1}
                };
            }
            REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
            CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
            CHECK(is_sliced_for(
                output_dir / "print.gcode",
                printer_model(load_profile_project(*printers.second))
            ));
        }

        // The name stored in the file names no printer, the value is a profile name as a whole.
        fs::remove_all(output_dir);
        fs::create_directories(output_dir);
        App::InitParams stored_name_params =
            make_project_slice_params(project_path, output_dir / "print.gcode");
        add_profiles(stored_name_params, "Renamed printer", *printers.second);
        const ErrorOutput errors;
        CHECK(App::CLI::run(stored_name_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
        INFO(errors.text());
        CHECK(errors.text().find("'Renamed printer:") != std::string::npos);
    }

    SECTION("Two values for one printer are refused")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        add_profiles(slice_params, project.first_name, *printers.first);
        add_profiles(slice_params, project.second_name, *printers.second);
        add_print_profile(
            slice_params,
            project.first_name + ":" + printers.first->print_profile_name
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("The profiles of a printer have to be complete")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params =
            make_project_slice_params(project.path, output_dir / "print.gcode");
        add_profiles(slice_params, project.first_name, *printers.first);
        add_printer_profile(
            slice_params,
            project.second_name + ":" + printers.second->printer_profile_name
        );
        add_print_profile(
            slice_params,
            project.second_name + ":" + printers.second->print_profile_name
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

TEST_CASE("CLI reads the profile options of model files as before", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path      = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path output_dir         = temp_dir.path() / "out";
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    fs::create_directories(output_dir);

    SECTION("Several material values are one list")
    {
        App::InitParams slice_params = make_params(profile_set);
        add_material_profile(slice_params, profile_set.material_profile_name);
        slice_params.input.input_files.push_back(cube_stl_path.string());
        slice_params.action.export_gcode = true;
        slice_params.misc.output         = (output_dir / "cube.gcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"cube.gcode"});
    }

    SECTION("A model file has no printer to name")
    {
        App::InitParams slice_params;
        add_profiles(slice_params, profile_set.printer_profile_name, profile_set);
        slice_params.input.input_files.push_back(cube_stl_path.string());
        slice_params.action.export_gcode = true;
        slice_params.misc.output         = (output_dir / "cube.gcode").string();
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }
}

namespace {

/**
 * @brief Exports @p project_path with the configuration @p options into a copy in
 * @p output_dir.
 * @return The copy, nothing when the CLI fails.
 */
std::optional<Project> export_with_options(
    const fs::path& project_path,
    const fs::path& output_dir,
    const std::vector<App::ConfigOptionValue>& options
)
{
    const fs::path copy_path = output_dir / "copy.3mf";
    fs::remove(copy_path);
    App::InitParams export_params;
    export_params.input.input_files.push_back(project_path.string());
    export_params.action.export_3mf = true;
    export_params.misc.output       = copy_path.string();
    export_params.config_options    = options;
    if (App::CLI::run(export_params) != EXIT_SUCCESS) {
        return std::nullopt;
    }
    return load_project(copy_path);
}

} // namespace

TEST_CASE("CLI gives the configuration options for the printers they name", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const std::string start_gcode = "; start given on the command line\n";

    SECTION("A value naming a printer is for that printer only")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        const std::string first_start_gcode =
            fff_option(load_project(project.path), 0, "start_gcode");
        REQUIRE(first_start_gcode != start_gcode);

        const std::optional<Project> copy = export_with_options(
            project.path,
            output_dir,
            {make_start_gcode(project.second_name + ":" + start_gcode)}
        );
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 0, "start_gcode") == first_start_gcode);
        CHECK(fff_option(copy.value(), 1, "start_gcode") == start_gcode);
    }

    SECTION("Each printer gets the value naming it")
    {
        const TwoPrinterProject project   = write_two_printers_project(temp_dir.path());
        const std::optional<Project> copy = export_with_options(
            project.path,
            output_dir,
            {make_start_gcode(project.first_name + ":; first\n"),
             make_start_gcode(project.second_name + ":; second\n")}
        );
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 0, "start_gcode") == "; first\n");
        CHECK(fff_option(copy.value(), 1, "start_gcode") == "; second\n");
    }

    SECTION("The printer name ends at the first colon, a leading colon names no printer")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        const std::string first_start_gcode =
            fff_option(load_project(project.path), 0, "start_gcode");
        const std::string text = "M117 " + project.first_name + ": ready\n";

        // Without a printer name for the only printer holding objects, the second one.
        std::optional<Project> copy =
            export_with_options(project.path, output_dir, {make_start_gcode(":" + text)});
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 0, "start_gcode") == first_start_gcode);
        CHECK(fff_option(copy.value(), 1, "start_gcode") == text);

        copy = export_with_options(
            project.path,
            output_dir,
            {make_start_gcode(project.second_name + ":" + text)}
        );
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 1, "start_gcode") == text);
    }

    SECTION("A value for a printer holding no objects is used with a warning")
    {
        // Objects only on the second printer.
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        const std::string text          = project.first_name + ":" + start_gcode;

        std::optional<Project> copy;
        {
            const ErrorOutput errors;
            copy = export_with_options(project.path, output_dir, {make_start_gcode(text)});
            INFO(errors.text());
            CHECK(
                errors.text().find("Warning: --start-gcode \"" + project.first_name + ":")
                != std::string::npos
            );
            CHECK(
                errors.text().find("start the value with a colon: the text after that colon")
                != std::string::npos
            );
            // Once per value.
            CHECK(errors.text().find("Warning:") == errors.text().rfind("Warning:"));
        }
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 0, "start_gcode") == start_gcode);

        // No warning with a leading colon: the value is for the printer holding the objects.
        const ErrorOutput errors;
        copy = export_with_options(project.path, output_dir, {make_start_gcode(":" + text)});
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 1, "start_gcode") == text);
        CHECK(errors.text().find("Warning") == std::string::npos);
    }

    SECTION("A value without a printer name is refused when several printers hold objects")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        const ErrorOutput errors;
        CHECK_FALSE(
            export_with_options(project.path, output_dir, {make_start_gcode(start_gcode)})
                .has_value()
        );
        INFO(errors.text());
        CHECK(
            errors.text()
                .find("several printers (" + project.first_name + ", " + project.second_name + ")")
            != std::string::npos
        );
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("A value given twice for one printer is refused")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        const ErrorOutput errors;
        CHECK_FALSE(
            export_with_options(
                project.path,
                output_dir,
                {make_start_gcode(project.second_name + ":; a\n"),
                 make_start_gcode(project.second_name + ":; b\n")}
            )
                .has_value()
        );
        INFO(errors.text());
        CHECK(
            errors.text().find(
                "--start-gcode is given more than once for the printer " + project.second_name
            )
            != std::string::npos
        );
    }

    SECTION("The output filename format takes no printer name")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        const ErrorOutput errors;
        CHECK_FALSE(
            export_with_options(
                project.path,
                output_dir,
                {make_output_filename_format(project.first_name + ":part.gcode")}
            )
                .has_value()
        );
        INFO(errors.text());
        CHECK(errors.text().find("takes no printer name") != std::string::npos);
    }

    SECTION("An error converting a value names its printer")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::ConfigOptionValue option   = make_start_gcode(project.second_name + ":x");
        option.convert                  = std::make_shared<const App::ConfigOptionConversion>(
            [](Domain::PrinterTechnology, const std::vector<std::string>&, bool)
                -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
            { return tl::make_unexpected(std::string{"--start-gcode: bad value"}); }
        );
        const ErrorOutput errors;
        CHECK_FALSE(export_with_options(project.path, output_dir, {option}).has_value());
        INFO(errors.text());
        CHECK(
            errors.text()
                .find("Error for the printer " + project.second_name + ": --start-gcode: bad value")
            != std::string::npos
        );
    }
}

TEST_CASE("CLI gives the configuration options of a single printer as before", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const std::string start_gcode     = "M117 " + profile_set.printer_profile_name + ": ready\n";

    SECTION("A project of one printer")
    {
        const fs::path project_path = write_two_bed_project(temp_dir.path(), profile_set);
        for (const std::string& value :
             {start_gcode, profile_set.printer_profile_name + ":" + start_gcode, ":" + start_gcode})
        {
            INFO(value);
            const std::optional<Project> copy =
                export_with_options(project_path, output_dir, {make_start_gcode(value)});
            REQUIRE(copy.has_value());
            CHECK(fff_option(copy.value(), 0, "start_gcode") == start_gcode);
        }
    }

    SECTION("An error converting a value naming the printer of a project of one printer names it")
    {
        const fs::path project_path = write_two_bed_project(temp_dir.path(), profile_set);
        App::ConfigOptionValue option =
            make_start_gcode(profile_set.printer_profile_name + ":" + start_gcode);
        option.convert = std::make_shared<const App::ConfigOptionConversion>(
            [](Domain::PrinterTechnology, const std::vector<std::string>&, bool)
                -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
            { return tl::make_unexpected(std::string{"--start-gcode: bad value"}); }
        );
        const ErrorOutput errors;
        CHECK_FALSE(export_with_options(project_path, output_dir, {option}).has_value());
        INFO(errors.text());
        CHECK(
            errors.text().find(
                "Error for the printer "
                + profile_set.printer_profile_name
                + ": --start-gcode: bad value"
            )
            != std::string::npos
        );
    }

    SECTION("A model file")
    {
        const fs::path copy_path      = output_dir / "cube.3mf";
        App::InitParams export_params = make_params(profile_set);
        export_params.input.input_files.push_back(
            write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()
        );
        export_params.action.export_3mf = true;
        export_params.misc.output       = copy_path.string();
        // The printer of a model file is given by the profiles, the value names no printer.
        export_params.config_options.push_back(make_start_gcode(start_gcode));
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
        CHECK(fff_option(load_project(copy_path), 0, "start_gcode") == start_gcode);
    }
}

TEST_CASE(
    "CLI refuses a configuration option naming a printer of the other technology",
    "[cli][sla][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const std::string fff_name        = resolved_profile_sets().front().printer_profile_name;
    const std::string sla_name        = resolved_sla_profile_sets().front().printer_profile_name;
    const std::string start_gcode     = "; start given on the command line\n";
    const fs::path project_path       = write_fff_and_sla_project(temp_dir.path(), true);
    const std::string fff_start_gcode = fff_option(load_project(project_path), 0, "start_gcode");
    REQUIRE(fff_start_gcode != start_gcode);

    SECTION("A value naming the SLA printer is an error")
    {
        const ErrorOutput errors;
        CHECK_FALSE(
            export_with_options(
                project_path,
                output_dir,
                {make_start_gcode(sla_name + ":" + start_gcode)}
            )
                .has_value()
        );
        INFO(errors.text());
        CHECK(
            errors.text().find(
                "Error for the printer "
                + sla_name
                + ": PrinterTechnology::SLA doesn't contains configuration key: start_gcode"
            )
            != std::string::npos
        );
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("A value naming the FFF printer is applied to it")
    {
        const std::optional<Project> copy = export_with_options(
            project_path,
            output_dir,
            {make_start_gcode(fff_name + ":" + start_gcode)}
        );
        REQUIRE(copy.has_value());
        CHECK(fff_option(copy.value(), 0, "start_gcode") == start_gcode);
    }

    SECTION("A value without a printer name for the SLA printer is skipped as before")
    {
        // Only the SLA printer holds objects, the object of the FFF printer is the second one
        // along X.
        empty_printers(project_path, {1});
        const ErrorOutput errors;
        const std::optional<Project> copy =
            export_with_options(project_path, output_dir, {make_start_gcode(start_gcode)});
        REQUIRE(copy.has_value());
        INFO(errors.text());
        CHECK(fff_option(copy.value(), 0, "start_gcode") == fff_start_gcode);
        CHECK(
            errors.text().find(
                "Error: PrinterTechnology::SLA doesn't contains configuration key: start_gcode"
            )
            != std::string::npos
        );
    }
}

TEST_CASE("CLI reads no printer name in the values for a model file", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const std::string notes           = profile_set.printer_profile_name + ": verify belt tension";
    const fs::path copy_path          = temp_dir.path() / "cube.3mf";

    App::InitParams export_params;
    SECTION("The printer is given by --load")
    {
        const fs::path config_path            = temp_dir.path() / "config.json";
        App::InitParams save_params           = make_params(profile_set);
        save_params.action.configuration_save = true;
        save_params.misc.output               = config_path.string();
        REQUIRE(App::CLI::run(save_params) == EXIT_SUCCESS);
        export_params.input.config_files = {config_path.string()};
    }
    SECTION("The printer is given by the profiles")
    {
        export_params = make_params(profile_set);
    }
    export_params.input.input_files.push_back(
        write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()
    );
    export_params.action.export_3mf = true;
    export_params.misc.output       = copy_path.string();
    export_params.config_options.push_back(make_string_option("printer_notes", notes));
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    const Project copy = load_project(copy_path);
    // The value starts with the name of the printer of the model.
    REQUIRE(
        copy.config_containers().front()->selected_preset().hw_config.name
        == profile_set.printer_profile_name
    );
    CHECK(fff_option(copy, 0, "printer_notes") == notes);
}

namespace {

/**
 * @brief Returns the layer height given on the command line as @p value, which may start with a
 * printer name. Converted as the command line converts a number of the print settings.
 */
App::ConfigOptionValue make_layer_height(const std::string& value)
{
    App::ConfigOptionValue result = make_string_option("layer_height", value);
    result.convert                = std::make_shared<const App::ConfigOptionConversion>(
        [](const Domain::PrinterTechnology technology,
           const std::vector<std::string>& arguments,
           bool) -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            if (technology != Domain::PrinterTechnology::FFF) {
                return std::nullopt;
            }
            const Domain::ConfigPackFDM config_pack;
            Domain::ConfigItem item{*config_pack.print.items.find("layer_height")};
            item.set(std::stod(arguments.at(0)));
            return item;
        }
    );
    return result;
}

} // namespace

TEST_CASE("CLI names the printer of a project as loaded before --load", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const TwoPrinters& printers = two_printers();
    const fs::path project_path = write_two_bed_project(temp_dir.path(), *printers.first);
    const fs::path config_path  = temp_dir.path() / "config.json";
    const fs::path copy_path    = temp_dir.path() / "copy.3mf";

    App::InitParams save_params           = make_params(*printers.second);
    save_params.action.configuration_save = true;
    save_params.misc.output               = config_path.string();
    REQUIRE(App::CLI::run(save_params) == EXIT_SUCCESS);

    // The value starting with the name of the printer of --load is a value without a printer
    // name, the printer of the file is named by its name.
    const std::string notes = printers.second->printer_profile_name + ": verify belt tension";
    App::InitParams export_params;
    export_params.input.input_files.push_back(project_path.string());
    export_params.input.config_files = {config_path.string()};
    export_params.action.export_3mf = true;
    export_params.misc.output       = copy_path.string();
    export_params.config_options    = {
        make_string_option("printer_notes", notes),
        make_layer_height(printers.first->printer_profile_name + ":0.15")
    };
    const ErrorOutput errors;
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
    INFO(errors.text());

    const Project copy = load_project(copy_path);
    // --load replaced the printer of the file.
    REQUIRE(
        copy.config_containers().front()->selected_preset().hw_config.name
        == printers.second->printer_profile_name
    );
    CHECK(fff_option(copy, 0, "printer_notes") == notes);
    const Domain::ConfigPack config_pack = copy.config_containers().front()->build_print_config();
    CHECK(
        std::get<Domain::ConfigPackFDM>(config_pack).print.items.opt("layer_height").get<double>()
        == 0.15
    );
}

TEST_CASE("CLI arranges an object on no bed for the selected printer only", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path two_bed_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path two_printer_path =
        write_two_printer_project(two_bed_path, temp_dir.path() / "two_printers.3mf", true);

    // The second printer gets a bed twice as large, and the project an object on no bed that is
    // too wide for the bed of the first printer but fits the bed of the second one.
    Project project = load_project(two_printer_path);
    REQUIRE(project.config_containers().size() == 2);
    const Domain::BoundingBox2d first_bed = project.config_containers()[0]->bed().contour_aabb();
    const Vec2d first_bed_size            = first_bed.max - first_bed.min;
    {
        Domain::ConfigContainer& second_printer = *project.config_containers()[1];
        Domain::Preset::SelectedPreset& preset  = second_printer.mutable_selected_preset();
        Domain::ConfigPack config               = preset.config();
        Domain::ConfigPackFDM& fdm              = std::get<Domain::ConfigPackFDM>(config);
        fdm.printer.items.opt("bed_shape")
            .set(
                std::vector<Vec2d>{
                    {0., 0.},
                    {2. * first_bed_size.x(), 0.},
                    2. * first_bed_size,
                    {0., 2. * first_bed_size.y()}
                }
            );
        preset = Domain::Preset::SelectedPreset::make(preset.metadata(), config);
    }
    Domain::ModelObject* wide = project.model().add_object();
    wide->name                = "wide";
    Biz::Algorithms::ModelObject::add_volume(
        wide,
        Domain::TriangleMesh{
            Biz::Algorithms::TriangleMesh::its_make_cube(1.3 * first_bed_size.x(), 20., 5.)
        }
    );
    Biz::Algorithms::ModelObject::ensure_on_bed(*wide);
    wide->add_instance()->set_offset(
        Vec3d{-10. * first_bed_size.x(), -10. * first_bed_size.y(), 0.}
    );
    const fs::path project_path = temp_dir.path() / "unplaced.3mf";
    store_3mf(project_path.string(), project);

    // The CLI never arranges a loaded 3MF project (it implies --dont-arrange), so the arrange of
    // the slicing runs on the project as loaded.
    App::InitParams params;
    params.input.input_files.push_back(project_path.string());
    params.transform.dont_arrange = true;
    App::CLI::CLIRuntime runtime{params};
    runtime.load_standard_preset_bundle();
    std::vector<Domain::SelectionId> project_ids;
    REQUIRE(App::CLI::load_print_data(runtime, project_ids, params));
    REQUIRE(project_ids.size() == 1);
    runtime.project_interactor().select_project(project_ids.front());
    const Project& arranged = runtime.project_interactor().project(project_ids.front());
    REQUIRE(arranged.config_containers().size() == 2);
    const Domain::ConfigContainer& second_printer = *arranged.config_containers()[1];
    REQUIRE(second_printer.bed().contour_aabb().max.x() > first_bed.max.x());
    const auto found = std::ranges::find_if(
        arranged.model().objects,
        [](const Domain::ModelObject* object) { return object->name == "wide"; }
    );
    REQUIRE(found != arranged.model().objects.end());
    const Domain::ModelInstance* wide_instance = (*found)->instances.front();
    REQUIRE(
        std::ranges::find(arranged.unplaced_model_instances(), wide_instance)
        != arranged.unplaced_model_instances().end()
    );

    REQUIRE(App::CLI::arrange_and_wait(runtime, project_ids.front(), false));

    // The arrange of the selected printer cannot place it and leaves it alone; the second
    // printer does not get it.
    for (const auto& bed_instance : second_printer.bed_instances()) {
        CHECK(
            std::ranges::find(bed_instance->model_instances, wide_instance)
            == bed_instance->model_instances.end()
        );
    }
}

TEST_CASE(
    "CLI --duplicate of a loaded project arranges only the selected printer",
    "[cli][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path two_bed_path =
        write_two_bed_project(temp_dir.path(), resolved_profile_sets().front());
    const fs::path two_printer_path =
        write_two_printer_project(two_bed_path, temp_dir.path() / "two_printers.3mf", true);

    // Small objects, the one of the second printer near a corner of its bed, away from where the
    // arrange would put it.
    Project project = load_project(two_printer_path);
    REQUIRE(project.config_containers().size() == 2);
    const std::vector<Domain::ModelObject*> objects = objects_along_x(project);
    REQUIRE(objects.size() == 2);
    for (Domain::ModelObject* object : objects) {
        Domain::Transformation transformation = object->instances.front()->get_transformation();
        transformation.set_scaling_factor(Vec3d{0.2, 0.2, 1.});
        object->instances.front()->set_transformation(transformation);
    }
    const Domain::BoundingBox2d second_bed = world_bed_bounding_box(project, 1, 0);
    move_instance_center(
        *objects[1]->instances.front(),
        second_bed.min + (second_bed.max - second_bed.min) * 0.2
    );
    const std::string second_name = objects[1]->name;
    const fs::path project_path   = temp_dir.path() / "small.3mf";
    store_3mf(project_path.string(), project);

    const Project loaded = load_project(project_path);
    REQUIRE(loaded.config_containers().size() == 2);
    const std::size_t second_beds = loaded.config_containers()[1]->bed_instances().size();
    const auto loaded_second      = std::ranges::find_if(
        loaded.model().objects,
        [&](const Domain::ModelObject* object) { return object->name == second_name; }
    );
    REQUIRE(loaded_second != loaded.model().objects.end());
    // The beds of the printers are laid out again on loading, so the placement is compared on the
    // bed.
    const Vec3d second_offset = (*loaded_second)->instances.front()->get_offset()
        - loaded.config_containers()[1]->bed_instances().front()->transformation.get_offset();

    // A loaded 3MF implies --dont-arrange: --duplicate keeps the arrange of the selected printer.
    const fs::path duplicated_path = temp_dir.path() / "duplicated.3mf";
    App::InitParams params;
    params.input.input_files.push_back(project_path.string());
    params.transform.duplicate = 2;
    params.action.export_3mf   = true;
    params.misc.output         = duplicated_path.string();
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);

    const Project duplicated = load_project(duplicated_path);
    REQUIRE(duplicated.config_containers().size() == 2);
    CHECK(duplicated.config_containers()[1]->bed_instances().size() == second_beds);
    const auto found = std::ranges::find_if(
        duplicated.model().objects,
        [&](const Domain::ModelObject* object) { return object->name == second_name; }
    );
    REQUIRE(found != duplicated.model().objects.end());
    REQUIRE((*found)->instances.size() == 2);
    CHECK((*found)->instances.front()->get_offset().isApprox(
        second_offset
            + duplicated.config_containers()[1]
                  ->bed_instances()
                  .front()
                  ->transformation.get_offset(),
        1e-3
    ));
}

TEST_CASE(
    "CLI keeps the place of the objects of a 3MF without configuration when told so",
    "[cli][timeout]"
)
{
    // Two stacked 20 mm cubes of a CAD export, the upper one at 20 mm.
    const ScopedTempDir temp_dir;
    const fs::path input_path = temp_dir.path() / "stack.3mf";
    {
        std::string objects;
        for (int i = 0; i < 2; ++i) {
            const double z0 = 20. * i;
            const double z1 = z0 + 20.;
            std::string vertices;
            for (int v = 0; v < 8; ++v) {
                vertices += "<vertex x=\""
                    + std::to_string((v & 1) ? 30. : 10.)
                    + "\" y=\""
                    + std::to_string((v & 2) ? 30. : 10.)
                    + "\" z=\""
                    + std::to_string((v & 4) ? z1 : z0)
                    + "\"/>";
            }
            static constexpr int faces[12][3] = {
                {0, 2, 3},
                {0, 3, 1},
                {4, 5, 7},
                {4, 7, 6},
                {0, 1, 5},
                {0, 5, 4},
                {2, 6, 7},
                {2, 7, 3},
                {0, 4, 6},
                {0, 6, 2},
                {1, 3, 7},
                {1, 7, 5},
            };
            std::string triangles;
            for (const auto& face : faces) {
                triangles += "<triangle v1=\""
                    + std::to_string(face[0])
                    + "\" v2=\""
                    + std::to_string(face[1])
                    + "\" v3=\""
                    + std::to_string(face[2])
                    + "\"/>";
            }
            objects += "<object id=\""
                + std::to_string(i + 1)
                + "\" type=\"model\"><mesh><vertices>"
                + vertices
                + "</vertices><triangles>"
                + triangles
                + "</triangles></mesh></object>";
        }
        const std::string model =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<model xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
            "unit=\"millimeter\"><resources>"
            + objects
            + "</resources><build><item objectid=\"1\"/><item objectid=\"2\"/></build></model>";
        const std::string content_types =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
            "<Default Extension=\"rels\" "
            "ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"model\" "
            "ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/></Types>";
        const std::string rels =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" "
            "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/></Relationships>";
        using Biz::Algorithms::ZipArchive;
        ZipArchive archive = ZipArchive::open(input_path.string(), ZipArchive::Mode::Write);
        REQUIRE(archive.is_open());
        for (const auto& [name, content] :
             {std::pair{std::string{"[Content_Types].xml"}, content_types},
              std::pair{std::string{"_rels/.rels"}, rels},
              std::pair{std::string{"3D/3dmodel.model"}, model}})
        {
            REQUIRE(archive.add_entry(name, content.data(), content.size()));
        }
        REQUIRE(archive.close());
    }

    const fs::path output_path = temp_dir.path() / "stack.stl";
    // Without profiles, so that the file loads as a project.
    App::InitParams params;
    params.input.input_files.push_back(input_path.string());
    params.action.export_stl       = true;
    params.transform.dont_arrange  = true;
    params.transform.ensure_on_bed = false;
    params.misc.output             = output_path.string();
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);

    const auto mesh = Biz::load_stl(output_path.string());
    REQUIRE(mesh.has_value());
    const Domain::BoundingBox3d box = mesh->bounding_box();
    // The cubes stay stacked where the file has them, nothing is moved onto the bed.
    CHECK(box.min.x() == Catch::Approx(10.).margin(1e-3));
    CHECK(box.min.y() == Catch::Approx(10.).margin(1e-3));
    CHECK(box.max.x() == Catch::Approx(30.).margin(1e-3));
    CHECK(box.min.z() == Catch::Approx(0.).margin(1e-3));
    CHECK(box.max.z() == Catch::Approx(40.).margin(1e-3));
}

TEST_CASE("CLI fills the preset name placeholders of the custom G-code", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const TestProfileSet& profile_set = resolved_profile_sets().front();
    App::InitParams slice_params      = make_params(profile_set);
    slice_params.input.input_files    = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode  = true;
    slice_params.config_options.push_back(make_string_option(
        "end_gcode",
        "; PRESET NAMES <{printer_preset}>|<{print_preset}>|<{filament_preset[0]}>"
        "|<{physical_printer_preset}>"
    ));
    // The output file name gets the printer preset name too, without the spaces. ASCII, so that
    // the test can read the comment.
    slice_params.config_options.push_back(make_output_filename_format("{printer_preset}.gcode"));
    slice_params.misc.output = output_dir.string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    const std::vector<std::string> file_names = list_file_names(output_dir);
    REQUIRE(file_names.size() == 1);
    const std::string gcode = read_file(output_dir / file_names.front());
    const size_t line_begin = gcode.find("; PRESET NAMES <");
    REQUIRE(line_begin != std::string::npos);
    const std::string line = gcode.substr(line_begin, gcode.find('\n', line_begin) - line_begin);
    INFO(line);

    // The printer preset name is not the printer profile name of the command line (that one
    // names the printer model and the nozzle), it is the one the output file name gets.
    const size_t printer_end = line.find(">|<");
    REQUIRE(printer_end != std::string::npos);
    std::string printer_name = line.substr(16, printer_end - 16);
    CHECK_FALSE(printer_name.empty());
    std::erase_if(printer_name, [](const char c) { return c == ' '; });
    CHECK(printer_name + ".gcode" == file_names.front());
    // The print and material preset names are the profile names of the command line. The CLI
    // selects no physical printer.
    CHECK(
        line.substr(printer_end)
        == ">|<"
            + profile_set.print_profile_name
            + ">|<"
            + profile_set.material_profile_name
            + ">|<>"
    );
}
