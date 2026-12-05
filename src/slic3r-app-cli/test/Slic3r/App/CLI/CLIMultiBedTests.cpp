#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>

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
        slice_params.misc.beds = {2};
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("Several beds get the bed number")
    {
        slice_params.misc.beds = {2, 1, 2};
        REQUIRE(App::CLI::run(slice_params) == EXIT_SUCCESS);
        CHECK(
            list_file_names(output_dir)
            == std::vector<std::string>{"print_bed1.gcode", "print_bed2.gcode"}
        );
    }

    SECTION("A bed that does not exist is an error")
    {
        slice_params.misc.beds = {1, 3};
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
        slice_params.misc.beds = {2};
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

    SECTION("A file is not overwritten by another bed")
    {
        slice_params.config_overrides.push_back(
            make_output_filename_format("part{bed_number - bed_number}.gcode")
        );
        // The first bed is kept, the second one fails.
        CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"part0.gcode"});
    }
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
