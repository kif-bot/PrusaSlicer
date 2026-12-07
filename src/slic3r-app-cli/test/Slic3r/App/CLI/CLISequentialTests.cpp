#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/CLI/ProcessActions.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <sstream>
#include <streambuf>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/iostream.hpp>

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Vec3d;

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

    const Domain::Project project = Biz::FileLoadingLogic::
        load_file_as_project(exported_3mf_path, Domain::Preset::Bundle{}, nullptr);
    return project.config_containers().front()->bed().contour_aabb();
}

/**
 * @brief --complete-objects as given on the command line.
 */
App::ConfigOptionValue complete_objects()
{
    App::ConfigOptionValue result;
    result.option    = "--complete-objects";
    result.key       = "complete_objects";
    result.arguments = {"1"};
    result.convert   = std::make_shared<const App::ConfigOptionConversion>(
        [](const Domain::PrinterTechnology, const std::vector<std::string>&, bool)
            -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            const Domain::ConfigPackFDM config_pack;
            Domain::ConfigItem item{*config_pack.print.items.find("complete_objects")};
            item.set(true);
            return item;
        }
    );
    return result;
}

/**
 * @brief --output-filename-format as given on the command line.
 */
App::ConfigOptionValue output_filename_format(const std::string& format)
{
    App::ConfigOptionValue result;
    result.option    = "--output-filename-format";
    result.key       = "output_filename_format";
    result.arguments = {format};
    result.job_wide  = true;
    result.convert   = std::make_shared<const App::ConfigOptionConversion>(
        [](const Domain::PrinterTechnology, const std::vector<std::string>& arguments, bool)
            -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            const Domain::ConfigPackFDM config_pack;
            Domain::ConfigItem item{*config_pack.print.items.find("output_filename_format")};
            item.set(arguments.at(0));
            return item;
        }
    );
    return result;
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

struct SequentialRun
{
    int exit_code;
    std::vector<std::string> output_files;
    std::string errors;
};

/**
 * @brief Slices two 20 x 20 mm boxes of the given height, kept at their position on the bed, with
 * sequential printing.
 * @param gap Distance between the boxes in X.
 */
SequentialRun slice_two_boxes(double height, double gap, bool fail_on_sequential_collision)
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const Vec3d first_corner{bed.min.x() + 10., bed.min.y() + 10., 0.};
    App::InitParams slice_params   = make_params(profile_set);
    slice_params.input.input_files = {
        write_box_stl(temp_dir.path(), "first.stl", Vec3d{20., 20., height}, first_corner).string(),
        write_box_stl(
            temp_dir.path(),
            "second.stl",
            Vec3d{20., 20., height},
            first_corner + Vec3d{20. + gap, 0., 0.}
        )
            .string()
    };
    slice_params.config_options.push_back(complete_objects());
    slice_params.transform.merge        = true;
    slice_params.transform.dont_arrange = true;
    slice_params.action.export_gcode    = true;
    slice_params.misc.output            = (output_dir / "print.gcode").string();
    if (fail_on_sequential_collision) {
        slice_params.misc.fail_on_sequential_collision = true;
    }

    const ErrorOutput errors;
    const int exit_code = App::CLI::run(slice_params);
    return {exit_code, list_file_names(output_dir), errors.text()};
}

/**
 * @brief Writes a sequential print project of two beds, each with one flat box covering more than a
 * half of the bed. A 10 mm box is added 1 mm in front of the box of the second bed, where the
 * nozzle hits that box. The project without the 10 mm box is left as two_beds.3mf in the same
 * directory.
 */
fs::path write_two_bed_project_with_collision(const fs::path& directory)
{
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const Vec2d size                  = (bed.max - bed.min) * 0.6;
    const fs::path arranged_path      = directory / "two_beds.3mf";

    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = {
        write_box_stl(directory, "box_a.stl", Vec3d{size.x(), size.y(), 2.}).string(),
        write_box_stl(directory, "box_b.stl", Vec3d{size.x(), size.y(), 2.}).string()
    };
    export_params.config_options.push_back(complete_objects());
    export_params.transform.merge   = true;
    export_params.action.export_3mf = true;
    export_params.misc.output       = arranged_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    Domain::Project project = Biz::FileLoadingLogic::
        load_file_as_project(arranged_path, Domain::Preset::Bundle{}, nullptr);
    REQUIRE(project.model().objects.size() == 2);
    // The box of the second bed is the one further in X.
    const Domain::ModelObject* second_bed_box = *std::ranges::max_element(
        project.model().objects,
        [](const Domain::ModelObject* a, const Domain::ModelObject* b)
        { return a->instances.front()->get_offset().x() < b->instances.front()->get_offset().x(); }
    );
    const Domain::BoundingBox3d box = Biz::Algorithms::ModelObject::
        instance_bounding_box(*second_bed_box, *second_bed_box->instances.front());

    Domain::ModelObject* small = project.model().add_object();
    small->name                = "small";
    Biz::Algorithms::ModelObject::add_volume(
        small,
        Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_cube(10., 10., 10.)}
    );
    Biz::Algorithms::ModelObject::ensure_on_bed(*small);
    Domain::ModelInstance* instance = small->add_instance();
    instance->set_offset(Vec3d{(box.min.x() + box.max.x()) / 2., box.min.y() - 11., 0.});

    const fs::path project_path = directory / "two_beds_collision.3mf";
    store_3mf(project_path.string(), project);
    return project_path;
}

/**
 * @param block_second_bed_output Makes the output file of the second bed impossible to create (a
 * directory of its name).
 * @param filename_format Output filename format, the one of the project when empty.
 */
SequentialRun slice_project(
    const fs::path& project_path,
    bool fail_on_sequential_collision,
    bool block_second_bed_output                      = false,
    const std::optional<std::string>& filename_format = std::nullopt
)
{
    const fs::path output_dir = project_path.parent_path() / "out";
    fs::remove_all(output_dir);
    fs::create_directories(output_dir);
    if (block_second_bed_output) {
        fs::create_directories(output_dir / "print_bed2.gcode");
    }

    App::InitParams slice_params;
    slice_params.input.input_files.push_back(project_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = (output_dir / "print.gcode").string();
    if (fail_on_sequential_collision) {
        slice_params.misc.fail_on_sequential_collision = true;
    }
    if (filename_format.has_value()) {
        slice_params.config_options.push_back(output_filename_format(filename_format.value()));
        slice_params.misc.output = output_dir.string();
    }

    const ErrorOutput errors;
    const int exit_code = App::CLI::run(slice_params);
    return {exit_code, list_file_names(output_dir), errors.text()};
}

} // namespace

TEST_CASE("CLI reports a sequential collision as a warning", "[cli][sequential][timeout]")
{
    // 1 mm apart: the nozzle of every printer model hits the first box.
    const SequentialRun run = slice_two_boxes(10., 1., false);
    CHECK(run.exit_code == EXIT_SUCCESS);
    CHECK(run.output_files == std::vector<std::string>{"print.gcode"});
    CHECK(
        run.errors.find("Warning: Extruder will crash into first.stl while printing second.stl.")
        != std::string::npos
    );
}

TEST_CASE(
    "CLI fails on a sequential collision with --fail-on-sequential-collision",
    "[cli][sequential][timeout]"
)
{
    const SequentialRun run = slice_two_boxes(10., 1., true);
    CHECK(run.exit_code == App::CLI::exit_code_sequential_collision);
    CHECK(run.output_files.empty());
    CHECK(run.errors.find("Extruder will crash into first.stl") != std::string::npos);
}

TEST_CASE(
    "CLI exports a sequential print without collision with --fail-on-sequential-collision",
    "[cli][sequential][timeout]"
)
{
    // Low boxes far apart are out of the reach of every extruder model.
    const SequentialRun run = slice_two_boxes(1., 120., true);
    CHECK(run.exit_code == EXIT_SUCCESS);
    CHECK(run.output_files == std::vector<std::string>{"print.gcode"});
    CHECK(run.errors.find("crash") == std::string::npos);
}

TEST_CASE("CLI reports a sequential collision on the second bed", "[cli][sequential][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path project_path = write_two_bed_project_with_collision(temp_dir.path());

    SECTION("As a warning")
    {
        const SequentialRun run = slice_project(project_path, false);
        CHECK(run.exit_code == EXIT_SUCCESS);
        CHECK(run.output_files == std::vector<std::string>{"print_bed1.gcode", "print_bed2.gcode"});
        CHECK(run.errors.find("Warning: Bed 2: Extruder will crash into") != std::string::npos);
        CHECK(run.errors.find("Bed 1:") == std::string::npos);
    }

    SECTION("With --fail-on-sequential-collision, the first bed is not exported either")
    {
        const SequentialRun run = slice_project(project_path, true);
        CHECK(run.exit_code == App::CLI::exit_code_sequential_collision);
        CHECK(run.output_files.empty());
    }

    SECTION("The output file of the second bed cannot be created")
    {
        // Without the option, the first bed is exported and the run fails for the second bed.
        const SequentialRun run = slice_project(project_path, false, true);
        CHECK(run.exit_code == EXIT_FAILURE);
        CHECK(fs::is_regular_file(project_path.parent_path() / "out" / "print_bed1.gcode"));
        CHECK(fs::is_directory(project_path.parent_path() / "out" / "print_bed2.gcode"));
    }

    SECTION("The output file of the second bed cannot be created, with the option")
    {
        // The second bed is still checked: its collision fails the run, nothing is exported.
        const SequentialRun run = slice_project(project_path, true, true);
        CHECK(run.exit_code == App::CLI::exit_code_sequential_collision);
        CHECK(!fs::exists(project_path.parent_path() / "out" / "print_bed1.gcode"));
        CHECK(fs::is_directory(project_path.parent_path() / "out" / "print_bed2.gcode"));
        CHECK(run.errors.find("Warning: Bed 2: Extruder will crash into") != std::string::npos);
    }

    // Both beds are named into one file, which is known before slicing.
    const std::string one_file_format = "part{bed_number - bed_number}.gcode";

    SECTION("Both beds named into one file")
    {
        // Without the option, the run fails before slicing.
        const SequentialRun run = slice_project(project_path, false, false, one_file_format);
        CHECK(run.exit_code == EXIT_FAILURE);
        CHECK(run.output_files.empty());
        CHECK(run.errors.find("Extruder will crash into") == std::string::npos);
    }

    SECTION("Both beds named into one file, with the option")
    {
        // The beds are still checked: the collision decides the exit code.
        const SequentialRun run = slice_project(project_path, true, false, one_file_format);
        CHECK(run.exit_code == App::CLI::exit_code_sequential_collision);
        CHECK(run.output_files.empty());
        CHECK(run.errors.find("Warning: Bed 2: Extruder will crash into") != std::string::npos);
    }

    SECTION("Both beds named into one file, with the option and without a collision")
    {
        const SequentialRun run = slice_project(
            project_path.parent_path() / "two_beds.3mf",
            true,
            false,
            one_file_format
        );
        CHECK(run.exit_code == EXIT_FAILURE);
        CHECK(run.output_files.empty());
        CHECK(run.errors.find("into the same file") != std::string::npos);
    }
}

TEST_CASE(
    "CLI checks the sequential collisions of an output path that cannot be inspected",
    "[cli][sequential][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path project_path = write_two_bed_project_with_collision(temp_dir.path());

    // A symbolic link to itself: looking up the directory of the output fails.
    const fs::path loop = temp_dir.path() / "loop";
    boost::system::error_code link_error;
    fs::create_symlink(loop, loop, link_error);
    if (link_error) {
        SKIP("Symbolic links cannot be created: " << link_error.message());
    }

    const auto slice =
        [](const fs::path& project, const fs::path& output, bool fail_on_sequential_collision)
    {
        App::InitParams slice_params;
        slice_params.input.input_files.push_back(project.string());
        slice_params.action.export_gcode = true;
        slice_params.misc.output         = output.string();
        if (fail_on_sequential_collision) {
            slice_params.misc.fail_on_sequential_collision = true;
        }
        const ErrorOutput errors;
        const int exit_code = App::CLI::run(slice_params);
        return std::pair{exit_code, errors.text()};
    };
    const fs::path clean_project_path = temp_dir.path() / "two_beds.3mf";

    // The output file is in the loop, or the output is the loop itself, which must not be taken
    // for a file name to add the bed suffix to.
    for (const fs::path& output : {loop / "print.gcode", loop}) {
        DYNAMIC_SECTION("Output " << output.filename().string())
        {
            SECTION("Without the option, the run fails")
            {
                CHECK(slice(project_path, output, false).first == EXIT_FAILURE);
            }

            SECTION("With the option, the collision decides the exit code")
            {
                const auto [exit_code, errors] = slice(project_path, output, true);
                CHECK(exit_code == App::CLI::exit_code_sequential_collision);
                CHECK(errors.find("Warning: Bed 2: Extruder will crash into") != std::string::npos);
            }

            SECTION("With the option and without a collision, the output fails")
            {
                const auto [exit_code, errors] = slice(clean_project_path, output, true);
                CHECK(exit_code == EXIT_FAILURE);
                CHECK(errors.find("Bed 1: Cannot") != std::string::npos);
                CHECK(errors.find("Bed 2: Cannot") != std::string::npos);
            }

            // Nothing is written next to the loop either.
            CHECK(!fs::exists(temp_dir.path() / "loop_bed1.gcode"));
            CHECK(!fs::exists(temp_dir.path() / "loop_bed2.gcode"));
            CHECK(!fs::exists(temp_dir.path() / "loop_bed1"));
            CHECK(!fs::exists(temp_dir.path() / "loop_bed2"));
        }
    }
}

TEST_CASE(
    "CLI refuses --fail-on-sequential-collision with the exports done before slicing",
    "[cli][sequential]"
)
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_params(profile_set);
    params.input.input_files.push_back(write_cube_stl(temp_dir.path(), "cube.stl", 10.).string());
    params.action.export_gcode               = true;
    params.misc.fail_on_sequential_collision = true;

    SECTION("A model export")
    {
        params.action.export_stl = true;
        params.misc.output       = output_dir.string();
    }
    SECTION("The configuration schema")
    {
        params.action.dump_json_model      = true;
        params.misc.config_model_json_file = (output_dir / "schema.json").string();
        params.misc.output                 = (output_dir / "print.gcode").string();
    }

    CHECK(App::CLI::run(params) == EXIT_FAILURE);
    CHECK(list_file_names(output_dir).empty());
}
