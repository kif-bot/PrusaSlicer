#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/CLI/ProcessActions.hpp"
#include "Slic3r/App/CLI/ProcessTransform.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/ArrangeInteractor.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "libslic3r/SequentialArrange.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <streambuf>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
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

/**
 * @brief Object labels as OctoPrint comments ("; printing object <name>") in the G-code.
 */
App::ConfigOptionValue octoprint_labels()
{
    App::ConfigOptionValue result;
    result.option    = "--gcode-label-objects";
    result.key       = "gcode_label_objects";
    result.arguments = {"octoprint"};
    result.convert   = std::make_shared<const App::ConfigOptionConversion>(
        [](const Domain::PrinterTechnology, const std::vector<std::string>&, bool)
            -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            const Domain::ConfigPackFDM config_pack;
            Domain::ConfigItem item{*config_pack.print.items.find("gcode_label_objects")};
            item.set(Domain::LabelObjectsStyle::Octoprint);
            return item;
        }
    );
    return result;
}

/**
 * @brief The profile set of the Core One. Its extruder model has a box over the whole bed above
 * 170 mm, so an object taller than that can only be printed last.
 */
const TestProfileSet* core_one_profile_set()
{
    for (const TestProfileSet& profile_set : resolved_profile_sets()) {
        if (profile_set.printer_profile_name == "Prusa CORE One & One+ 0.4 HF") {
            return &profile_set;
        }
    }
    return nullptr;
}

/**
 * @brief Sets the test hooks of the sequential arrange while it lives.
 */
class ScopedSequentialArrangeTestHooks
{
public:
    explicit ScopedSequentialArrangeTestHooks(App::CLI::SequentialArrangeTestHooks hooks)
    {
        App::CLI::set_sequential_arrange_test_hooks(std::move(hooks));
    }

    ~ScopedSequentialArrangeTestHooks()
    {
        App::CLI::set_sequential_arrange_test_hooks({});
    }

    ScopedSequentialArrangeTestHooks(const ScopedSequentialArrangeTestHooks&)            = delete;
    ScopedSequentialArrangeTestHooks& operator=(const ScopedSequentialArrangeTestHooks&) = delete;
};

/**
 * @brief Parameters exporting a 3MF and slicing a single 20 mm box with sequential printing, placed
 * by --center: the sequential arrange is checked before the 3MF is written, and the slicing applies
 * the checked result after it.
 */
App::InitParams center_and_slice_params(const fs::path& directory, const fs::path& output_dir)
{
    App::InitParams params = make_params(resolved_profile_sets().front());
    params.config_options.push_back(complete_objects());
    params.input.input_files   = {write_cube_stl(directory, "cube.stl", 20.).string()};
    params.transform.center    = Vec2d{50., 50.};
    params.action.export_3mf   = true;
    params.action.export_gcode = true;
    params.misc.output         = output_dir.string();
    return params;
}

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
 * @brief Slices two 20 x 20 x 5 mm boxes, kept at their position on the bed, printed together
 * (not sequentially), with --fail-on-sequential-collision.
 * @param gap Distance between the boxes in X, negative when they overlap.
 */
SequentialRun slice_two_boxes_together(double gap)
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const Vec3d first_corner{bed.min.x() + 10., bed.min.y() + 10., 0.};
    App::InitParams slice_params   = make_params(profile_set);
    slice_params.input.input_files = {
        write_box_stl(temp_dir.path(), "first.stl", Vec3d{20., 20., 5.}, first_corner).string(),
        write_box_stl(
            temp_dir.path(),
            "second.stl",
            Vec3d{20., 20., 5.},
            first_corner + Vec3d{20. + gap, 0., 0.}
        )
            .string()
    };
    slice_params.transform.merge                   = true;
    slice_params.transform.dont_arrange            = true;
    slice_params.action.export_gcode               = true;
    slice_params.misc.output                       = (output_dir / "print.gcode").string();
    slice_params.misc.fail_on_sequential_collision = true;

    const ErrorOutput errors;
    const int exit_code = App::CLI::run(slice_params);
    return {exit_code, list_file_names(output_dir), errors.text()};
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

TEST_CASE("CLI reports a conflict of G-code paths as a warning", "[cli][sequential][timeout]")
{
    // The boxes overlap by 5 mm, the paths of the two objects cross. It is not a sequential
    // collision, so the strict run still exports.
    const SequentialRun run = slice_two_boxes_together(-5.);
    CHECK(run.exit_code == EXIT_SUCCESS);
    CHECK(run.output_files == std::vector<std::string>{"print.gcode"});
    CHECK(
        run.errors.find("Warning: Conflicts in G-code paths have been detected at print height")
        != std::string::npos
    );
    // The objects are named in either order.
    CHECK((
        run.errors.find("(first.stl <-> second.stl)") != std::string::npos
        || run.errors.find("(second.stl <-> first.stl)") != std::string::npos
    ));
}

TEST_CASE("CLI reports no conflict of G-code paths for objects apart", "[cli][sequential][timeout]")
{
    const SequentialRun run = slice_two_boxes_together(10.);
    CHECK(run.exit_code == EXIT_SUCCESS);
    CHECK(run.output_files == std::vector<std::string>{"print.gcode"});
    CHECK(run.errors.find("Conflicts in G-code paths") == std::string::npos);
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

TEST_CASE(
    "CLI --arrange with complete_objects arranges for sequential printing",
    "[cli][sequential][timeout]"
)
{
    // A tall box given first, then a short one: printed in the given order, the gantry hits the
    // tall box while the short one is printed.
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const TestProfileSet* profile_set = core_one_profile_set();
    REQUIRE(profile_set != nullptr);
    App::InitParams params   = make_params(*profile_set);
    params.input.input_files = {
        write_box_stl(temp_dir.path(), "tall.stl", Vec3d{20., 20., 180.}).string(),
        write_box_stl(temp_dir.path(), "short.stl", Vec3d{20., 20., 5.}).string()
    };
    params.config_options.push_back(complete_objects());
    params.config_options.push_back(octoprint_labels());
    params.transform.merge                   = true;
    params.action.export_gcode               = true;
    params.misc.output                       = (output_dir / "print.gcode").string();
    params.misc.fail_on_sequential_collision = true;

    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});

    boost::nowide::ifstream gcode((output_dir / "print.gcode").string());
    std::string line;
    std::vector<std::string> order;
    bool layers{false};
    while (std::getline(gcode, line)) {
        // The header lists all objects before the first layer.
        layers = layers || line.starts_with(";LAYER_CHANGE");
        if (layers && line.starts_with("; printing object ")) {
            const std::string name = line.substr(std::string("; printing object ").size());
            if (order.empty() || order.back() != name) {
                order.push_back(name);
            }
        }
    }
    CAPTURE(order);
    REQUIRE(order.size() == 2);
    CHECK(order[0].starts_with("short"));
    CHECK(order[1].starts_with("tall"));
}

TEST_CASE(
    "CLI names an object whose mesh is beyond the coordinate range of the sequential check",
    "[cli][sequential][timeout]"
)
{
    // A 10 mm cube whose mesh lies 2200 mm from the origin of its instance, the instance moved back
    // onto the bed: its hull does not fit the scaled coordinates (about 2147 mm). A loaded 3MF
    // implies --dont-arrange: the CLI checks it, it does not arrange it. The arrange of such a
    // mesh, loaded from an STL, is tested below.
    const ScopedTempDir temp_dir;
    const TestProfileSet* profile_set = core_one_profile_set();
    REQUIRE(profile_set != nullptr);
    const fs::path arranged_path    = temp_dir.path() / "cubes.3mf";
    App::InitParams export_params   = make_params(*profile_set);
    export_params.input.input_files = {
        write_cube_stl(temp_dir.path(), "far.stl", 10.).string(),
        write_cube_stl(temp_dir.path(), "near.stl", 10.).string()
    };
    export_params.config_options.push_back(complete_objects());
    export_params.transform.merge   = true;
    export_params.action.export_3mf = true;
    export_params.misc.output       = arranged_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

    Domain::Project project = Biz::FileLoadingLogic::
        load_file_as_project(arranged_path, Domain::Preset::Bundle{}, nullptr);
    REQUIRE(project.model().objects.size() == 2);
    const auto far_object = std::ranges::find_if(
        project.model().objects,
        [](const Domain::ModelObject* object) { return object->name == "far.stl"; }
    );
    REQUIRE(far_object != project.model().objects.end());
    const Vec3d far{2200., 0., 0.};
    Domain::ModelVolume& volume = *(*far_object)->volumes.front();
    volume.set_offset(volume.get_offset() + far);
    Domain::ModelInstance& instance = *(*far_object)->instances.front();
    instance.set_offset(instance.get_offset() - far);
    (*far_object)->invalidate_bounding_box();
    const fs::path project_path = temp_dir.path() / "far.3mf";
    store_3mf(project_path.string(), project);

    // The 3MF keeps the mesh far from its origin, the instance on the bed.
    {
        const Domain::Project stored = Biz::FileLoadingLogic::
            load_file_as_project(project_path, Domain::Preset::Bundle{}, nullptr);
        const auto stored_far = std::ranges::find_if(
            stored.model().objects,
            [](const Domain::ModelObject* object) { return object->name == "far.stl"; }
        );
        REQUIRE(stored_far != stored.model().objects.end());
        const Domain::ModelObject& object = **stored_far;
        CHECK(object.volumes.front()->get_offset().x() > 2190.);
        const Domain::BoundingBox3d box =
            Biz::Algorithms::ModelObject::instance_bounding_box(object, *object.instances.front());
        CAPTURE(box.min, box.max);
        const Domain::BoundingBox2d bed = bed_bounding_box(*profile_set);
        CHECK(box.min.x() > bed.min.x());
        CHECK(box.max.x() < bed.max.x());
    }

    const std::string warning =
        "Warning: Sequential printing could not be checked for collisions: far.stl with the "
        "extruder and gantry";

    SECTION("As a warning, by name")
    {
        const SequentialRun run = slice_project(project_path, false);
        CAPTURE(run.errors);
        CHECK(run.exit_code == EXIT_SUCCESS);
        CHECK(run.output_files == std::vector<std::string>{"print.gcode"});
        CHECK(run.errors.find(warning) != std::string::npos);
    }

    SECTION("With --fail-on-sequential-collision, the run fails as for a collision")
    {
        const SequentialRun run = slice_project(project_path, true);
        CAPTURE(run.errors);
        CHECK(run.exit_code == App::CLI::exit_code_sequential_collision);
        CHECK(run.output_files.empty());
        CHECK(run.errors.find(warning) != std::string::npos);
    }
}

TEST_CASE(
    "CLI names an object whose mesh is beyond the coordinate range of the sequential arrange",
    "[cli][sequential][timeout]"
)
{
    // An STL keeps the coordinates of its mesh: a 10 mm box 2195 to 2205 mm from the origin of the
    // mesh does not fit the scaled coordinates (about 2147 mm) wherever the arrange puts it.
    const ScopedTempDir temp_dir;
    const TestProfileSet* profile_set = core_one_profile_set();
    REQUIRE(profile_set != nullptr);
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    App::InitParams params   = make_params(*profile_set);
    params.input.input_files = {
        write_box_stl(temp_dir.path(), "far.stl", Vec3d{10., 10., 10.}, Vec3d{2195., -5., 0.})
            .string(),
        write_cube_stl(temp_dir.path(), "near.stl", 10.).string()
    };
    params.config_options.push_back(complete_objects());
    params.transform.merge     = true;
    params.action.export_gcode = true;
    params.misc.output         = (output_dir / "print.gcode").string();

    SECTION("Without the option") {}

    SECTION("With --fail-on-sequential-collision, the failure is not a collision")
    {
        params.misc.fail_on_sequential_collision = true;
    }

    const ErrorOutput errors;
    const int exit_code = App::CLI::run(params);
    CAPTURE(errors.text());
    CHECK(exit_code == App::CLI::exit_code_sequential_arrange_failed);
    CHECK(list_file_names(output_dir).empty());
    CHECK(
        errors.text().find(
            "Error: far.stl with the extruder and gantry, or its position relative to the origin "
            "of its mesh, exceeds the coordinate range of the arrange for sequential print."
        )
        != std::string::npos
    );
}

TEST_CASE(
    "CLI fails when the arrange for sequential printing fails, and rotates on request",
    "[cli][sequential][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // A thin bar longer than the bed fits only diagonally (as in the test of --arrange-rotations
    // without complete_objects).
    const double bar_length  = 1.1 * std::max(bed.max.x() - bed.min.x(), bed.max.y() - bed.min.y());
    App::InitParams params   = make_params(profile_set);
    params.input.input_files = {
        write_box_stl(temp_dir.path(), "bar.stl", Vec3d{bar_length, 5., 2.}).string()
    };
    params.config_options.push_back(complete_objects());
    params.action.export_gcode = true;
    params.misc.output         = (output_dir / "print.gcode").string();

    SECTION("Without rotations, the bar is too large: the run fails")
    {
        const ErrorOutput errors;
        CHECK(App::CLI::run(params) == App::CLI::exit_code_sequential_arrange_failed);
        CHECK(list_file_names(output_dir).empty());
        CHECK(errors.text().find("Error: One of the objects is too large") != std::string::npos);
    }

    SECTION("The failure is not a collision, also with --fail-on-sequential-collision")
    {
        params.misc.fail_on_sequential_collision = true;
        CHECK(App::CLI::run(params) == App::CLI::exit_code_sequential_arrange_failed);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("Nothing is written before the arrange fails, also by --save or --export-3mf")
    {
        // --save and the model exports write before the slicing; the arrange runs before them.
        params.action.configuration_save = true;
        params.action.export_3mf         = true;
        params.misc.output               = (output_dir / "config.json").string();
        const ErrorOutput errors;
        CHECK(App::CLI::run(params) == App::CLI::exit_code_sequential_arrange_failed);
        CHECK(list_file_names(output_dir).empty());
        CHECK(errors.text().find("Error: One of the objects is too large") != std::string::npos);
    }

    SECTION("With rotations, the bar is rotated onto the bed")
    {
        params.transform.arrange_rotations       = true;
        params.misc.fail_on_sequential_collision = true;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
    }

    SECTION("The arrange of --merge does not fail the run before --scale makes the bar fit")
    {
        // The arrange of --merge sees the bar too large, the arrange before the slicing sees it
        // scaled.
        params.input.input_files.push_back(
            write_box_stl(temp_dir.path(), "box.stl", Vec3d{20., 20., 10.}).string()
        );
        params.transform.merge                   = true;
        params.transform.scale                   = Domain::FloatOrPercentage{0.5};
        params.misc.fail_on_sequential_collision = true;
        const ErrorOutput errors;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"print.gcode"});
        CHECK(errors.text().find("too large") == std::string::npos);
    }

    SECTION("The arrange of --duplicate does not fail the run before --scale makes the bar fit")
    {
        params.transform.duplicate               = 2;
        params.transform.scale                   = Domain::FloatOrPercentage{0.5};
        params.misc.fail_on_sequential_collision = true;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(!list_file_names(output_dir).empty());
    }

    SECTION("Without slicing, a failed arrange of --merge writes nothing either")
    {
        params.action.export_gcode = false;
        params.action.export_3mf   = true;
        params.transform.merge     = true;
        params.misc.output         = (output_dir / "bar.3mf").string();
        const ErrorOutput errors;
        CHECK(App::CLI::run(params) == App::CLI::exit_code_sequential_arrange_failed);
        CHECK(list_file_names(output_dir).empty());
        CHECK(errors.text().find("Error: One of the objects is too large") != std::string::npos);
    }

    SECTION("Without slicing, a failed arrange of --duplicate writes nothing either")
    {
        params.action.export_gcode       = false;
        params.action.export_stl         = true;
        params.action.configuration_save = true;
        params.transform.duplicate       = 2;
        params.misc.output               = (output_dir / "bar.stl").string();
        CHECK(App::CLI::run(params) == App::CLI::exit_code_sequential_arrange_failed);
        CHECK(list_file_names(output_dir).empty());
    }

    SECTION("Without slicing, the arrange of --merge decides after --scale")
    {
        params.input.input_files.push_back(
            write_box_stl(temp_dir.path(), "box.stl", Vec3d{20., 20., 10.}).string()
        );
        params.action.export_gcode = false;
        params.action.export_3mf   = true;
        params.transform.merge     = true;
        params.transform.scale     = Domain::FloatOrPercentage{0.5};
        params.misc.output         = (output_dir / "bar.3mf").string();
        const ErrorOutput errors;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"bar.3mf"});
        CHECK(errors.text().find("too large") == std::string::npos);
    }

    SECTION("Without slicing, the arrange of --duplicate decides after --scale")
    {
        params.action.export_gcode = false;
        params.action.export_stl   = true;
        params.transform.duplicate = 2;
        params.transform.scale     = Domain::FloatOrPercentage{0.5};
        params.misc.output         = (output_dir / "bar.stl").string();
        const ErrorOutput errors;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"bar.stl"});
        CHECK(errors.text().find("too large") == std::string::npos);
    }
}

TEST_CASE(
    "CLI keeps the ordinary arrange of --duplicate with --dont-arrange and complete_objects",
    "[cli][sequential][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const Domain::BoundingBox2d bed   = bed_bounding_box(profile_set);
    const fs::path output_dir         = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    // The bar longer than the bed. Without the arrange before slicing, the sequential arrange
    // would fail unreported, so --duplicate keeps the ordinary arrange, as before: the slicing
    // refuses the bar outside the bed (exit code 1, not 4), after --save wrote its file.
    const double bar_length = 1.1 * std::max(bed.max.x() - bed.min.x(), bed.max.y() - bed.min.y());
    const fs::path bar_path = write_box_stl(temp_dir.path(), "bar.stl", Vec3d{bar_length, 5., 2.});

    App::InitParams params = make_params(profile_set);
    params.config_options.push_back(complete_objects());
    params.transform.duplicate       = 2;
    params.action.export_gcode       = true;
    params.action.configuration_save = true;
    params.misc.output               = (output_dir / "config.json").string();

    SECTION("--dont-arrange given")
    {
        params.input.input_files      = {bar_path.string()};
        params.transform.dont_arrange = true;
    }

    SECTION("--dont-arrange implied by a loaded 3MF")
    {
        const fs::path project_path     = temp_dir.path() / "bar.3mf";
        App::InitParams export_params   = make_params(profile_set);
        export_params.input.input_files = {bar_path.string()};
        export_params.config_options.push_back(complete_objects());
        export_params.transform.dont_arrange = true;
        export_params.action.export_3mf      = true;
        export_params.misc.output            = project_path.string();
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
        params.input.input_files = {project_path.string()};
    }

    const ErrorOutput errors;
    CHECK(App::CLI::run(params) == EXIT_FAILURE);
    CHECK(list_file_names(output_dir) == std::vector<std::string>{"config.json"});
    CHECK(errors.text().find("too large") == std::string::npos);
}

TEST_CASE(
    "CLI arranges transformed copies of several objects on several beds for sequential printing",
    "[cli][sequential][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const TestProfileSet* profile_set = core_one_profile_set();
    REQUIRE(profile_set != nullptr);
    const Domain::BoundingBox2d bed = bed_bounding_box(*profile_set);
    const double large = 0.55 * std::min(bed.max.x() - bed.min.x(), bed.max.y() - bed.min.y());

    // Two copies of each, rotated: the large ones need a bed each. Every bed is sliced and checked
    // by the slicing itself.
    App::InitParams params   = make_params(*profile_set);
    params.input.input_files = {
        write_box_stl(temp_dir.path(), "tall.stl", Vec3d{20., 20., 180.}).string(),
        write_box_stl(temp_dir.path(), "large.stl", Vec3d{large, large, 10.}).string(),
        write_box_stl(temp_dir.path(), "small.stl", Vec3d{30., 15., 40.}).string()
    };
    params.config_options.push_back(complete_objects());
    params.transform.merge                   = true;
    params.transform.duplicate               = 2;
    params.transform.rotation                = Vec3d{0., 0., 30.};
    params.action.export_gcode               = true;
    params.misc.output                       = (output_dir / "print.gcode").string();
    params.misc.fail_on_sequential_collision = true;

    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    const std::vector<std::string> files = list_file_names(output_dir);
    CAPTURE(files);
    CHECK(files.size() >= 2);
    CHECK(std::ranges::find(files, "print_bed1.gcode") != files.end());
    CHECK(std::ranges::find(files, "print_bed2.gcode") != files.end());
}

TEST_CASE(
    "CLI keeps an explicit placement in the model exports with complete_objects",
    "[cli][sequential][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    const TestProfileSet* profile_set = core_one_profile_set();
    REQUIRE(profile_set != nullptr);
    App::InitParams params = make_params(*profile_set);
    params.config_options.push_back(complete_objects());
    params.transform.merge = true;
    params.misc.output     = output_dir.string();

    // The bounding boxes of the instances in the exported 3MF, in the order of the model, and the
    // names of its objects.
    std::vector<std::string> exported_names;
    const auto exported_boxes = [&]()
    {
        const std::vector<std::string> files = list_file_names(output_dir);
        const auto model                     = std::ranges::find_if(
            files,
            [](const std::string& file) { return fs::path{file}.extension() == ".3mf"; }
        );
        REQUIRE(model != files.end());
        const Domain::Project project = Biz::FileLoadingLogic::
            load_file_as_project(output_dir / *model, Domain::Preset::Bundle{}, nullptr);
        std::vector<Domain::BoundingBox3d> boxes;
        exported_names.clear();
        for (const Domain::ModelObject* object : project.model().objects) {
            exported_names.push_back(object->name);
            for (const Domain::ModelInstance* instance : object->instances) {
                boxes.push_back(
                    Biz::Algorithms::ModelObject::instance_bounding_box(*object, *instance)
                );
            }
        }
        return boxes;
    };

    SECTION("--center: the 3MF is centered, the G-code is arranged and sliced")
    {
        // A tall box given first: the arrange for slicing must print it last.
        params.input.input_files = {
            write_box_stl(temp_dir.path(), "tall.stl", Vec3d{20., 20., 180.}).string(),
            write_box_stl(temp_dir.path(), "low.stl", Vec3d{20., 20., 5.}).string()
        };
        params.transform.center    = Vec2d{50., 50.};
        params.action.export_3mf   = true;
        params.action.export_gcode = true;
        const ErrorOutput errors;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        const std::vector<std::string> files = list_file_names(output_dir);
        CAPTURE(files);
        CHECK(files.size() == 2);
        CHECK(
            std::ranges::any_of(
                files,
                [](const std::string& file) { return fs::path{file}.extension() == ".gcode"; }
            )
        );
        CHECK(errors.text().find("Extruder will crash") == std::string::npos);

        const std::vector<Domain::BoundingBox3d> boxes = exported_boxes();
        REQUIRE(boxes.size() == 2);
        Vec2d min{boxes[0].min.x(), boxes[0].min.y()};
        Vec2d max{boxes[0].max.x(), boxes[0].max.y()};
        for (const Domain::BoundingBox3d& box : boxes) {
            min = min.cwiseMin(Vec2d{box.min.x(), box.min.y()});
            max = max.cwiseMax(Vec2d{box.max.x(), box.max.y()});
        }
        CAPTURE(min, max);
        CHECK(((min + max) / 2.).isApprox(Vec2d{50., 50.}, 1e-3));
        // The model keeps the order of the input, as without the sequential arrange; only the
        // G-code prints the tall box last.
        CHECK(exported_names == std::vector<std::string>{"tall.stl", "low.stl"});
    }

    SECTION("--duplicate-grid and --align-xy: the 3MF keeps the grid")
    {
        // The two tall copies cannot share a bed for sequential printing: the arrange would put
        // them on two beds.
        params.input.input_files = {
            write_box_stl(temp_dir.path(), "tall.stl", Vec3d{20., 20., 180.}).string()
        };
        params.transform.duplicate_grid = std::array<uint32_t, 2>{2, 1};
        params.transform.align_xy       = Vec2d{20., 20.};
        params.action.export_3mf        = true;
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);

        // The copies side by side, 6 mm apart (the grid distance), from the aligned corner.
        const std::vector<Domain::BoundingBox3d> boxes = exported_boxes();
        REQUIRE(boxes.size() == 2);
        CHECK(Vec2d{boxes[0].min.x(), boxes[0].min.y()}.isApprox(Vec2d{20., 20.}, 1e-3));
        CHECK(Vec2d{boxes[1].min.x(), boxes[1].min.y()}.isApprox(Vec2d{46., 20.}, 1e-3));
    }

    SECTION("--duplicate-grid and --align-xy: a failed arrange still writes nothing")
    {
        const Domain::BoundingBox2d bed = bed_bounding_box(*profile_set);
        const double bar_length =
            1.1 * std::max(bed.max.x() - bed.min.x(), bed.max.y() - bed.min.y());
        params.input.input_files = {
            write_box_stl(temp_dir.path(), "bar.stl", Vec3d{bar_length, 5., 2.}).string()
        };
        params.transform.duplicate_grid = std::array<uint32_t, 2>{2, 1};
        params.transform.align_xy       = Vec2d{20., 20.};
        params.action.export_3mf        = true;
        const ErrorOutput errors;
        CHECK(App::CLI::run(params) == App::CLI::exit_code_sequential_arrange_failed);
        CHECK(list_file_names(output_dir).empty());
        CHECK(errors.text().find("Error: One of the objects is too large") != std::string::npos);
    }
}

TEST_CASE(
    "CLI slices with the sequential arrange checked before the model exports, without solving "
    "again",
    "[cli][sequential][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    App::InitParams params = center_and_slice_params(temp_dir.path(), output_dir);

    // A second solve after the 3MF is written could fail, or give another result, when the 3MF is
    // already written. Two solves with the same result cannot be told apart by the output: count
    // them.
    std::size_t solves{0};
    const ScopedSequentialArrangeTestHooks hooks{
        App::CLI::SequentialArrangeTestHooks{.on_solve = [&solves]() { ++solves; }}
    };
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    CHECK(solves == 1);

    const std::vector<std::string> files = list_file_names(output_dir);
    CAPTURE(files);
    CHECK(files.size() == 2);
    CHECK(
        std::ranges::any_of(
            files,
            [](const std::string& file) { return fs::path{file}.extension() == ".3mf"; }
        )
    );
    CHECK(
        std::ranges::any_of(
            files,
            [](const std::string& file) { return fs::path{file}.extension() == ".gcode"; }
        )
    );
}

namespace {

struct HookedRun
{
    int exit_code;
    std::size_t solves;
    std::vector<std::string> output_files;
    std::string errors;
};

/**
 * @brief Runs center_and_slice_params() with @p hooks, and counts the solves.
 */
HookedRun run_center_and_slice(App::CLI::SequentialArrangeTestHooks hooks)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    App::InitParams params = center_and_slice_params(temp_dir.path(), output_dir);

    std::size_t solves{0};
    hooks.on_solve = [&solves]() { ++solves; };
    const ScopedSequentialArrangeTestHooks scoped_hooks{std::move(hooks)};
    const ErrorOutput errors;
    const int exit_code = App::CLI::run(params);
    return {exit_code, solves, list_file_names(output_dir), errors.text()};
}

/**
 * @brief Replaces the result of the only checked printer by @p change of a copy of it.
 */
std::function<void(App::CLI::CheckedSequentialArranges&)>
change_checked_result(std::function<void(SequentialArrangeResult&)> change)
{
    return [change = std::move(change)](App::CLI::CheckedSequentialArranges& checked)
    {
        // A failed assertion must not throw through the run.
        CHECK(checked.size() == 1);
        if (checked.size() != 1 || checked.front().result == nullptr) {
            return;
        }
        SequentialArrangeResult result{*checked.front().result};
        change(result);
        checked.front().result = std::make_shared<const SequentialArrangeResult>(std::move(result));
    };
}

} // namespace

TEST_CASE(
    "CLI reports a failed sequential arrange after the model exports as an internal error",
    "[cli][sequential][timeout]"
)
{
    // The check before the 3MF succeeds, but the slicing, after the 3MF is written, cannot obtain
    // or apply its result. Exit code 4 tells that nothing was written, so it must not be used, and
    // the slicing must not solve again.
    App::CLI::SequentialArrangeTestHooks hooks;
    SECTION("The checked results of the project lack its printer")
    {
        hooks.on_checked = [](App::CLI::CheckedSequentialArranges& checked) { checked.clear(); };
    }
    SECTION("The checked results lack the project")
    {
        hooks.on_gate_passed =
            [](std::map<Domain::SelectionId, App::CLI::CheckedSequentialArranges>& checked)
        {
            CHECK(checked.size() == 1);
            checked.clear();
        };
    }
    SECTION("The checked result of the printer has no solver result")
    {
        hooks.on_checked = [](App::CLI::CheckedSequentialArranges& checked)
        {
            CHECK(checked.size() == 1);
            if (!checked.empty()) {
                checked.front().result.reset();
            }
        };
    }
    SECTION("The checked result places an instance that does not exist")
    {
        hooks.on_checked = change_checked_result(
            [](SequentialArrangeResult& result)
            {
                CHECK_FALSE(result.placements.empty());
                if (result.placements.empty()) {
                    return;
                }
                result.placements.front().instance_id = std::numeric_limits<std::size_t>::max();
            }
        );
    }
    SECTION("The checked result has nothing to place but names another project")
    {
        // Found under the keys of the project and of its printer, but the interactor refuses
        // it: it must not pass as a result with nothing to place.
        hooks.on_checked = [](App::CLI::CheckedSequentialArranges& checked)
        {
            CHECK(checked.size() == 1);
            if (checked.empty()) {
                return;
            }
            checked.front().result     = std::make_shared<const SequentialArrangeResult>();
            checked.front().project_id = Domain::INVALID_ID;
        };
    }

    const HookedRun run = run_center_and_slice(std::move(hooks));
    CAPTURE(run.errors, run.output_files);
    CHECK(run.exit_code != App::CLI::exit_code_sequential_arrange_failed);
    CHECK(run.exit_code == EXIT_FAILURE);
    CHECK(run.solves == 1);
    CHECK(run.errors.find("Internal error") != std::string::npos);
    // The 3MF was written before, nothing was sliced.
    REQUIRE(run.output_files.size() == 1);
    CHECK(fs::path{run.output_files.front()}.extension() == ".3mf");
}

TEST_CASE(
    "CLI applies a checked sequential arrange with nothing to place as no change",
    "[cli][sequential][timeout]"
)
{
    // Not a refusal: the interactor changes nothing for a result without placements.
    const HookedRun run = run_center_and_slice(
        App::CLI::SequentialArrangeTestHooks{
            .on_checked = change_checked_result(
                [](SequentialArrangeResult& result)
                {
                    result.placements.clear();
                    result.bed_count = 0;
                }
            )
        }
    );
    CAPTURE(run.errors, run.output_files);
    CHECK(run.exit_code == EXIT_SUCCESS);
    CHECK(run.solves == 1);
    CHECK(run.output_files.size() == 2);
}

TEST_CASE(
    "CLI fails before the model exports when a sequential check gives no result",
    "[cli][sequential][timeout]"
)
{
    // As a canceled check: no result, and no failure reported by the interactor.
    const HookedRun run = run_center_and_slice(
        App::CLI::SequentialArrangeTestHooks{
            .on_check_result = [](std::optional<Biz::CheckedSequentialArrange>& result)
            {
                CHECK(result.has_value());
                result.reset();
            }
        }
    );
    CAPTURE(run.errors);
    CHECK(run.exit_code == App::CLI::exit_code_sequential_arrange_failed);
    CHECK(run.solves == 1);
    CHECK(run.output_files.empty());
    CHECK(
        run.errors.find("Error: The arrange for sequential printing was not checked.")
        != std::string::npos
    );
}
