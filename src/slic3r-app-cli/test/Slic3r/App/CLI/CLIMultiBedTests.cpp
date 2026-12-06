#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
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
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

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
 * @brief Returns an override of the output filename format.
 */
Domain::ConfigItem make_output_filename_format(const std::string& output_filename_format)
{
    const Domain::ConfigPackFDM config_pack;
    const Domain::ConfigItem* item = config_pack.print.items.find("output_filename_format");
    REQUIRE(item != nullptr);

    Domain::ConfigItem result{*item};
    result.set(output_filename_format);
    return result;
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
        slice_params.config_overrides.push_back(
            make_output_filename_format("part{bed_number}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir) == std::vector<std::string>{"part1.gcode", "part2.gcode"}
        );
    }

    SECTION("The format without the bed number gets the suffix")
    {
        slice_params.config_overrides.push_back(make_output_filename_format("part.gcode"));
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == std::vector<std::string>{"part_bed1.gcode", "part_bed2.gcode"}
        );
    }

    SECTION("A format reading the bed number only as a text gets the suffix")
    {
        slice_params.config_overrides.push_back(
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
        slice_params.config_overrides.push_back(
            make_output_filename_format("part{bed_number - bed_number}.gcode")
        );
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("Names made from slicing statistics that collide are an error before any write")
    {
        slice_params.config_overrides.push_back(make_output_filename_format(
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
        slice_params.config_overrides.push_back(make_output_filename_format(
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
        slice_params.config_overrides.push_back(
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
        slice_params.config_overrides.push_back(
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
        slice_params.config_overrides.push_back(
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
        slice_params.config_overrides.push_back(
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
            params.config_overrides.push_back(make_output_filename_format(format));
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
    slice_params.config_overrides.push_back(make_output_filename_format("part.gcode"));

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
    slice_params.config_overrides.push_back(make_output_filename_format("stage.gcode"));
    slice_params.misc.output = (output_dir / "job.gcode").string();

    REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
    CHECK_FALSE(fs::is_symlink(output_dir / "job.gcode"));
    CHECK(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
    CHECK(fs::file_size(output_dir / "job.gcode") > 0);
    CHECK_FALSE(fs::exists(output_dir / "retired"));
}

TEST_CASE("CLI encodes the G-code by the configuration, not by --output", "[cli][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    slice_params.action.export_gcode = true;

    SECTION("A binary G-code is binary under a name without extension")
    {
        slice_params.config_overrides.push_back(make_output_filename_format("job.bgcode"));
        slice_params.misc.output = (output_dir / "job").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job"});
        CHECK(is_binary_gcode(output_dir / "job"));
    }

    SECTION("An ASCII G-code is ASCII under a binary G-code extension")
    {
        slice_params.config_overrides.push_back(make_output_filename_format("job.gcode"));
        slice_params.misc.output = (output_dir / "job.bgcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.bgcode"});
        CHECK_FALSE(is_binary_gcode(output_dir / "job.bgcode"));
    }

    SECTION("A G-code named without extension is ASCII under a binary G-code extension")
    {
        slice_params.config_overrides.push_back(make_output_filename_format("job"));
        slice_params.misc.output = (output_dir / "result.bgcode").string();
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"result.bgcode"});
        CHECK_FALSE(is_binary_gcode(output_dir / "result.bgcode"));
    }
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
    slice_params.config_overrides.push_back(make_output_filename_format("job.gcode"));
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
 * @brief Returns an override of the start G-code, an option of the printer.
 */
Domain::ConfigItem make_start_gcode(const std::string& start_gcode)
{
    const Domain::ConfigPackFDM config_pack;
    const Domain::ConfigItem* item = config_pack.printer.items.find("start_gcode");
    REQUIRE(item != nullptr);

    Domain::ConfigItem result{*item};
    result.set(start_gcode);
    return result;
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
        slice_params.config_overrides.push_back(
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
        slice_params.config_overrides.push_back(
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
        slice_params.config_overrides.push_back(
            make_output_filename_format("{printer_name}.gcode")
        );
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == sorted({project.first_name + "_bed1.gcode", project.second_name + "_bed1.gcode"})
        );
    }

    SECTION("Names that collide are an error before slicing")
    {
        // Reads both placeholders, but makes the same name for both printers.
        slice_params.config_overrides.push_back(make_output_filename_format(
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
        slice_params.config_overrides.push_back(make_output_filename_format("part.gcode"));
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"part.gcode"});
    }

    SECTION("The other options change the selected printer only")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path(), false);
        const std::string second_start_gcode =
            fff_option(load_project(project.path), 1, "start_gcode");
        const std::string start_gcode = "; start of the selected printer\n";
        REQUIRE(second_start_gcode != start_gcode);

        const fs::path copy_path = output_dir / "copy.3mf";
        App::InitParams export_params;
        export_params.input.input_files.push_back(project.path.string());
        export_params.action.export_3mf = true;
        export_params.misc.output       = copy_path.string();
        export_params.config_overrides.push_back(make_output_filename_format("part.gcode"));
        export_params.config_overrides.push_back(make_start_gcode(start_gcode));
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        const Project copy = load_project(copy_path);
        REQUIRE(copy.config_containers().size() == 2);
        CHECK(fff_option(copy, 0, "output_filename_format") == "part.gcode");
        CHECK(fff_option(copy, 1, "output_filename_format") == "part.gcode");
        CHECK(fff_option(copy, 0, "start_gcode") == start_gcode);
        // The other printer keeps its own start G-code of the project.
        CHECK(fff_option(copy, 1, "start_gcode") == second_start_gcode);
    }

    SECTION("To all printers holding objects")
    {
        const TwoPrinterProject project = write_two_printers_project(temp_dir.path());
        App::InitParams slice_params    = make_project_slice_params(project.path, output_dir);
        slice_params.config_overrides.push_back(make_output_filename_format("part.gcode"));
        const std::string start_gcode = "; start of the selected printer\n";
        slice_params.config_overrides.push_back(make_start_gcode(start_gcode));
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        const fs::path first_path  = output_dir / ("part_" + project.first_name + "_bed1.gcode");
        const fs::path second_path = output_dir / ("part_" + project.second_name + "_bed1.gcode");
        CHECK(
            list_file_names(output_dir)
            == sorted({first_path.filename().string(), second_path.filename().string()})
        );
        // The start G-code given on the command line is the one of the selected printer only.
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
