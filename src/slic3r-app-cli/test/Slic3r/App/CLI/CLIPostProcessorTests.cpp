#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/CLI/CLIPostProcessing.hpp"
#include "Slic3r/App/CLI/PluginPostProcess.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <streambuf>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/nowide/iostream.hpp>
#include <fmt/format.h>
#include <nlohmann/json.hpp>

// G-code post-processors on the command line (spec E06, 6.3, 7.6, 8.2, 10, 12 and 14): the lists
// given by --print-post-processors and --printer-post-processors, --plugin-dir, the limits, the
// renames of on_export(), the exit codes, `plugin post-process` and `plugin init --type`. The
// bundle org.test.cli of test/data/post-processors is described in its README.md.

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

const fs::path& plugins_dir()
{
    static const fs::path path{CLI_TEST_POST_PROCESSORS_DIR};
    return path;
}

fs::path bundle_dir()
{
    return plugins_dir() / "org.test.cli";
}

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    REQUIRE(bool(file));
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

/**
 * @brief Collects what is written to a stream while it lives.
 */
class StreamOutput
{
public:
    explicit StreamOutput(std::ostream& stream) :
        m_stream(stream),
        m_previous(stream.rdbuf(m_output.rdbuf()))
    {}

    ~StreamOutput()
    {
        m_stream.rdbuf(m_previous);
    }

    StreamOutput(const StreamOutput&)            = delete;
    StreamOutput& operator=(const StreamOutput&) = delete;

    std::string text() const
    {
        return m_output.str();
    }

private:
    std::ostream& m_stream;
    std::ostringstream m_output;
    std::streambuf* m_previous;
};

/**
 * @brief The entry of the marker post-processor with the parameters @p params (a JSON object).
 */
std::string marker_entry(const nlohmann::json& params = nlohmann::json::object())
{
    return nlohmann::json{
        {"plugin", "org.test.cli.marker"},
        {"version", "1.0.0"},
        {"enabled", true},
        {"params", params}
    }.dump();
}

/**
 * @brief One occurrence of a configuration option given on the command line as the launcher reads
 * it: a list of post-processors takes one entry per occurrence, a string option its value.
 */
App::ConfigOptionValue make_option(const std::string& key, const std::string& value)
{
    App::ConfigOptionValue result;
    result.option = "--" + key;
    std::ranges::replace(result.option, '_', '-');
    result.key          = key;
    result.arguments    = {value};
    const bool is_list  = key == "print_post_processors" || key == "printer_post_processors";
    result.joins_values = is_list;
    result.job_wide     = key == "output_filename_format";
    result.convert      = std::make_shared<const App::ConfigOptionConversion>(
        [key, is_list](
            const Domain::PrinterTechnology technology,
            const std::vector<std::string>& arguments,
            bool
        ) -> tl::expected<std::optional<Domain::ConfigItem>, std::string>
        {
            if (technology != Domain::PrinterTechnology::FFF) {
                return std::nullopt;
            }
            const Domain::ConfigPackFDM config_pack;
            const Domain::ConfigItem* item = config_pack.print.items.find(key);
            if (item == nullptr) {
                item = config_pack.printer.items.find(key);
            }
            if (item == nullptr) {
                return std::nullopt;
            }
            Domain::ConfigItem result{*item};
            if (is_list) {
                // An empty value is an empty list.
                std::vector<std::string> entries;
                std::ranges::copy_if(
                    arguments,
                    std::back_inserter(entries),
                    [](const std::string& entry) { return !entry.empty(); }
                );
                result.set(entries);
            } else {
                result.set(arguments.at(0));
            }
            return result;
        }
    );
    return result;
}

void add_print_post_processor(App::InitParams& params, const std::string& entry)
{
    params.config_options.push_back(make_option("print_post_processors", entry));
}

void add_printer_post_processor(App::InitParams& params, const std::string& entry)
{
    params.config_options.push_back(make_option("printer_post_processors", entry));
}

/**
 * @brief The parameters slicing a 20 mm cube into @p output with the bundle org.test.cli given by
 * --plugin-dir.
 */
App::InitParams make_slice_params(const fs::path& directory, const std::optional<fs::path>& output)
{
    App::InitParams params     = make_params(resolved_profile_sets().front());
    params.input.input_files   = {write_cube_stl(directory, "cube.stl", 20.).string()};
    params.action.export_gcode = true;
    params.misc.plugin_dirs    = {plugins_dir().string()};
    if (output.has_value()) {
        params.misc.output = output->string();
    }
    return params;
}

/**
 * @brief The position of @p text in @p content, which must contain it.
 */
std::size_t position(const std::string& content, const std::string& text)
{
    INFO(text);
    const std::size_t result = content.find(text);
    REQUIRE(result != std::string::npos);
    return result;
}

bool contains(const std::string& content, const std::string& text)
{
    return content.find(text) != std::string::npos;
}

/**
 * @brief Writes two flat boxes, each covering more than a half of the bed of the first profile set
 * in both directions, so that they are arranged onto two beds. Returns their paths.
 */
std::vector<std::string> write_boxes_for_two_beds(const fs::path& directory)
{
    const TestProfileSet& profile_set = resolved_profile_sets().front();
    const ScopedTempDir probe_dir;
    const fs::path probe_path       = probe_dir.path() / "cube.3mf";
    App::InitParams export_params   = make_params(profile_set);
    export_params.input.input_files = {write_cube_stl(probe_dir.path(), "cube.stl", 10.).string()};
    export_params.action.export_3mf = true;
    export_params.misc.output       = probe_path.string();
    REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
    const Domain::Project project =
        Biz::FileLoadingLogic::load_file_as_project(probe_path, Domain::Preset::Bundle{}, nullptr);
    const Domain::BoundingBox2d bed = project.config_containers().front()->bed().contour_aabb();

    const Domain::Vec2d size = (bed.max - bed.min) * 0.6;
    return {
        write_box_stl(directory, "box_a.stl", Domain::Vec3d{size.x(), size.y(), 2.}).string(),
        write_box_stl(directory, "box_b.stl", Domain::Vec3d{size.x(), size.y(), 2.}).string()
    };
}

/**
 * @brief Rewrites the entry @p entry_name of the ZIP archive @p archive_path by @p edit.
 */
template <typename Edit>
void edit_zip_entry(const fs::path& archive_path, const std::string& entry_name, const Edit& edit)
{
    using Biz::Algorithms::ZipArchive;
    std::vector<std::pair<std::string, std::string>> entries;
    {
        const ZipArchive archive = ZipArchive::open(archive_path.string(), ZipArchive::Mode::Read);
        REQUIRE(archive.is_open());
        for (int index = 0; index < archive.get_num_files(); ++index) {
            std::string name;
            REQUIRE(archive.get_filename(index, name));
            std::optional<std::string> content = read_zip_entry(archive_path, name);
            REQUIRE(content.has_value());
            entries.emplace_back(std::move(name), std::move(content.value()));
        }
    }
    const auto entry = std::ranges::
        find(entries, entry_name, [](const auto& candidate) { return candidate.first; });
    REQUIRE(entry != entries.end());
    edit(entry->second);

    ZipArchive archive = ZipArchive::open(archive_path.string(), ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    for (const auto& [name, content] : entries) {
        REQUIRE(archive.add_entry(name, content.data(), content.size()));
    }
    REQUIRE(archive.close());
}

/**
 * @brief Adds the removed option post_process to the first object of @p json holding the print
 * settings (layer_height), as a configuration of PrusaSlicer 3.0 before its removal saved it.
 * @return Whether such an object was found.
 */
bool add_post_process(nlohmann::ordered_json& json)
{
    if (json.is_object()) {
        if (json.contains("layer_height") && json.contains("perimeters")) {
            json["post_process"] = nlohmann::ordered_json::array({"/usr/local/bin/script.py"});
            return true;
        }
        for (auto& [key, value] : json.items()) {
            if (add_post_process(value)) {
                return true;
            }
        }
    } else if (json.is_array()) {
        for (nlohmann::ordered_json& value : json) {
            if (add_post_process(value)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

TEST_CASE("CLI runs a post-processor on the G-code of a bed", "[cli][post_processor][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_slice_params(temp_dir.path(), output_dir / "job.gcode");
    add_print_post_processor(params, marker_entry());

    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
    const std::string gcode = read_file(output_dir / "job.gcode");
    CHECK(position(gcode, "; CLI_MARKER header") < position(gcode, ";LAYER_CHANGE"));
    CHECK(position(gcode, ";LAYER_CHANGE") < position(gcode, "; CLI_MARKER body layer"));
    // The configuration block keeps the list of the bed.
    CHECK(contains(gcode, "; print_post_processors = "));
}

TEST_CASE(
    "CLI runs the post-processors on the ASCII G-code before it is binarized",
    "[cli][post_processor][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_slice_params(temp_dir.path(), output_dir / "job.bgcode");
    params.config_options.push_back(make_option("output_filename_format", "job.bgcode"));
    add_print_post_processor(params, marker_entry({{"text", "BINARY_MARKER"}}));

    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    REQUIRE(list_file_names(output_dir) == std::vector<std::string>{"job.bgcode"});
    CHECK(read_file(output_dir / "job.bgcode").starts_with("GCDE"));
    const std::string gcode = App::CLI::read_gcode_text((output_dir / "job.bgcode").string());
    CHECK(contains(gcode, "; BINARY_MARKER header"));
    CHECK(position(gcode, ";LAYER_CHANGE") < position(gcode, "; BINARY_MARKER body layer"));
}

TEST_CASE(
    "CLI runs the post-processors of the print settings before those of the printer settings",
    "[cli][post_processor][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    const fs::path project_path = temp_dir.path() / "project.3mf";

    // The lists of a project are replaced by those given on the command line.
    {
        App::InitParams export_params     = make_slice_params(temp_dir.path(), project_path);
        export_params.action.export_gcode = false;
        export_params.action.export_3mf   = true;
        add_print_post_processor(export_params, marker_entry({{"text", "PROJECT"}}));
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);
    }

    App::InitParams params;
    params.input.input_files   = {project_path.string()};
    params.action.export_gcode = true;
    params.misc.plugin_dirs    = {plugins_dir().string()};
    params.misc.output         = (output_dir / "job.gcode").string();

    SECTION("The project lists are used")
    {
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(contains(read_file(output_dir / "job.gcode"), "; PROJECT header"));
    }

    SECTION("The lists given replace them, in the order of the options")
    {
        add_printer_post_processor(params, marker_entry({{"text", "PRINTER"}}));
        add_print_post_processor(params, marker_entry({{"text", "FIRST"}}));
        add_print_post_processor(params, marker_entry({{"text", "SECOND"}}));

        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        const std::string gcode = read_file(output_dir / "job.gcode");
        CHECK_FALSE(contains(gcode, "PROJECT"));
        // The header lines are appended in the order the post-processors run.
        CHECK(position(gcode, "; FIRST header") < position(gcode, "; SECOND header"));
        CHECK(position(gcode, "; SECOND header") < position(gcode, "; PRINTER header"));
        // Each post-processor writes its line right after the first layer change, a later one
        // above those of the earlier ones.
        CHECK(position(gcode, "; PRINTER body") < position(gcode, "; SECOND body"));
        CHECK(position(gcode, "; SECOND body") < position(gcode, "; FIRST body"));
    }

    SECTION("An empty value gives an empty list")
    {
        add_print_post_processor(params, "");
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK_FALSE(contains(read_file(output_dir / "job.gcode"), "PROJECT"));
    }
}

TEST_CASE(
    "CLI completes the short form of a post-processor entry",
    "[cli][post_processor][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_slice_params(temp_dir.path(), output_dir / "job.gcode");

    SECTION("Without a version, the installed one")
    {
        add_print_post_processor(params, "org.test.cli.marker");
    }
    SECTION("With a version")
    {
        add_print_post_processor(params, "org.test.cli.marker@1.0.0");
    }
    SECTION("With the directory of the bundle itself")
    {
        params.misc.plugin_dirs = {bundle_dir().string()};
        add_print_post_processor(params, "org.test.cli.marker");
    }

    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    const std::string gcode = read_file(output_dir / "job.gcode");
    CHECK(contains(gcode, "; CLI_MARKER header"));
}

TEST_CASE("CLI fails a bed whose post-processing fails", "[cli][post_processor][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_slice_params(temp_dir.path(), output_dir / "job.gcode");
    std::string expected_error;
    SECTION("The post-processor fails")
    {
        add_print_post_processor(
            params,
            R"({"plugin":"org.test.cli.failing","version":"1.0.0","enabled":true,"params":{}})"
        );
        expected_error = "The command line test post-processor failed.";
    }
    SECTION("The post-processor is not installed")
    {
        add_print_post_processor(params, "org.test.cli.missing@1.0.0");
        expected_error = "org.test.cli.missing";
    }
    SECTION("The entry is not valid")
    {
        add_print_post_processor(params, R"({"plugin":"org.test.cli.marker"})");
        expected_error = "version";
    }
    SECTION("on_export() aborts the export")
    {
        add_print_post_processor(params, marker_entry({{"abort", true}}));
        expected_error = "The export was aborted by the test.";
    }
    SECTION("The post-processor runs longer than --post-process-timeout")
    {
        params.misc.post_process_timeout = 1;
        add_print_post_processor(params, marker_entry({{"spin", true}}));
        expected_error = "0 means unlimited";
    }

    const StreamOutput errors{boost::nowide::cerr};
    CHECK(App::CLI::run(params) == EXIT_FAILURE);
    INFO(errors.text());
    CHECK(contains(errors.text(), expected_error));
    CHECK(list_file_names(output_dir).empty());
}

TEST_CASE(
    "CLI fails before slicing for the short form of a post-processor that is not installed",
    "[cli][post_processor]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_slice_params(temp_dir.path(), output_dir / "job.gcode");
    params.misc.plugin_dirs.clear();
    add_print_post_processor(params, "org.test.cli.marker");

    const StreamOutput errors{boost::nowide::cerr};
    CHECK(App::CLI::run(params) == EXIT_FAILURE);
    INFO(errors.text());
    CHECK(contains(errors.text(), "--print-post-processors"));
    CHECK(contains(errors.text(), "org.test.cli.marker@<version>"));
    CHECK(list_file_names(output_dir).empty());
}

TEST_CASE("CLI prints the warnings of the post-processors", "[cli][post_processor][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params = make_slice_params(temp_dir.path(), output_dir / "job.gcode");
    add_print_post_processor(params, marker_entry({{"warn", "CLI_WARNING"}}));

    const StreamOutput errors{boost::nowide::cerr};
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    INFO(errors.text());
    // The warning of process() and of on_export().
    CHECK(contains(errors.text(), "CLI_WARNING"));
    CHECK(contains(errors.text(), "export CLI_WARNING"));
    CHECK(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
}

TEST_CASE(
    "CLI writes the file a post-processor renamed the output to",
    "[cli][post_processor][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path input_dir  = temp_dir.path() / "in";
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(input_dir);
    fs::create_directories(output_dir);

    SECTION("--output names a directory")
    {
        App::InitParams params = make_slice_params(input_dir, output_dir);
        add_print_post_processor(params, marker_entry({{"rename", "renamed.gcode"}}));
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"renamed.gcode"});
        CHECK(contains(read_file(output_dir / "renamed.gcode"), "; CLI_MARKER header"));
    }

    SECTION("No --output")
    {
        App::InitParams params = make_slice_params(input_dir, std::nullopt);
        add_print_post_processor(params, marker_entry({{"rename", "renamed.gcode"}}));
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(input_dir) == std::vector<std::string>{"cube.stl", "renamed.gcode"});
    }

    SECTION("--output names a file, which wins with a warning")
    {
        App::InitParams params = make_slice_params(input_dir, output_dir / "job.gcode");
        add_print_post_processor(params, marker_entry({{"rename", "renamed.gcode"}}));
        const StreamOutput errors{boost::nowide::cerr};
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        INFO(errors.text());
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"job.gcode"});
        CHECK(contains(errors.text(), "renamed the output to renamed.gcode"));
    }

    SECTION("An existing file is overwritten")
    {
        write_file(output_dir / "renamed.gcode", "old");
        App::InitParams params = make_slice_params(input_dir, output_dir);
        add_print_post_processor(params, marker_entry({{"rename", "renamed.gcode"}}));
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"renamed.gcode"});
        CHECK(contains(read_file(output_dir / "renamed.gcode"), "; CLI_MARKER header"));
    }
}

TEST_CASE("CLI post-processes every bed", "[cli][post_processor][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);

    App::InitParams params     = make_params(resolved_profile_sets().front());
    params.input.input_files   = write_boxes_for_two_beds(temp_dir.path());
    params.transform.merge     = true;
    params.action.export_gcode = true;
    params.misc.plugin_dirs    = {plugins_dir().string()};
    params.misc.output         = output_dir.string();

    SECTION("Each bed is renamed by its plate")
    {
        add_print_post_processor(params, marker_entry({{"rename", "plate{plate}.gcode"}}));
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        REQUIRE(
            list_file_names(output_dir) == std::vector<std::string>{"plate1.gcode", "plate2.gcode"}
        );
        CHECK(contains(read_file(output_dir / "plate1.gcode"), "; CLI_MARKER header"));
        CHECK(contains(read_file(output_dir / "plate2.gcode"), "; CLI_MARKER header"));
    }

    SECTION("Two beds renamed to the same file fail the second one")
    {
        add_print_post_processor(params, marker_entry({{"rename", "same.gcode"}}));
        const StreamOutput errors{boost::nowide::cerr};
        CHECK(App::CLI::run(params) == EXIT_FAILURE);
        INFO(errors.text());
        CHECK(list_file_names(output_dir) == std::vector<std::string>{"same.gcode"});
        CHECK(contains(errors.text(), "which is the output of another bed."));
    }
}

TEST_CASE(
    "CLI ignores the removed post_process of a PrusaSlicer 2.x configuration",
    "[cli][post_processor][legacy_config][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path gcode_path  = temp_dir.path() / "cube.gcode";
    const fs::path config_path = temp_dir.path() / "legacy.ini";

    std::string config = read_file(fs::path(CLI_TEST_DATA_DIR) / "legacy_2_9_7_mk4s_full.ini");
    const std::string line{"\npost_process = \n"};
    const std::size_t line_position = config.find(line);
    REQUIRE(line_position != std::string::npos);
    config.replace(line_position, line.size(), "\npost_process = /usr/local/bin/script.py\n");
    write_file(config_path, config);

    App::InitParams params;
    params.input.config_files  = {config_path.string()};
    params.input.input_files   = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    params.action.export_gcode = true;
    params.misc.output         = gcode_path.string();

    // Nothing asks whether to run the script, the slicing goes on without it.
    const StreamOutput output{boost::nowide::cout};
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    CHECK(fs::is_regular_file(gcode_path));
    CHECK_FALSE(contains(output.text(), "post-processing script"));
    CHECK_FALSE(contains(read_file(gcode_path), "post_process ="));
}

TEST_CASE(
    "CLI ignores the removed post_process of a configuration and of a project",
    "[cli][post_processor][timeout]"
)
{
    using Biz::Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH;
    const ScopedTempDir temp_dir;
    const fs::path gcode_path = temp_dir.path() / "cube.gcode";

    App::InitParams params;
    params.action.export_gcode = true;
    params.misc.output         = gcode_path.string();

    SECTION("A configuration")
    {
        const fs::path config_path            = temp_dir.path() / "config.json";
        App::InitParams save_params           = make_params(resolved_profile_sets().front());
        save_params.action.configuration_save = true;
        save_params.misc.output               = config_path.string();
        REQUIRE(App::CLI::run(save_params) == EXIT_SUCCESS);

        nlohmann::ordered_json config = nlohmann::ordered_json::parse(read_file(config_path));
        REQUIRE(add_post_process(config));
        write_file(config_path, config.dump());

        params.input.config_files = {config_path.string()};
        params.input.input_files  = {write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()};
    }

    SECTION("A project")
    {
        const fs::path project_path     = temp_dir.path() / "project.3mf";
        App::InitParams export_params   = make_params(resolved_profile_sets().front());
        export_params.input.input_files = {
            write_cube_stl(temp_dir.path(), "cube.stl", 20.).string()
        };
        export_params.action.export_3mf = true;
        export_params.misc.output       = project_path.string();
        REQUIRE(App::CLI::run(export_params) == EXIT_SUCCESS);

        edit_zip_entry(
            project_path,
            std::string{PRUSA_PROJECT_FILEPATH},
            [](std::string& content)
            {
                nlohmann::ordered_json project = nlohmann::ordered_json::parse(content);
                REQUIRE(add_post_process(project));
                content = project.dump();
            }
        );
        params.input.input_files = {project_path.string()};
    }

    const StreamOutput errors{boost::nowide::cerr};
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    INFO(errors.text());
    CHECK(fs::is_regular_file(gcode_path));
    CHECK_FALSE(contains(errors.text(), "post_process"));
}

TEST_CASE(
    "plugin post-process runs a post-processor on a G-code file",
    "[cli][post_processor][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path sliced_dir = temp_dir.path() / "sliced";
    fs::create_directories(sliced_dir);

    // A G-code exported without post-processors.
    std::string input_name;
    SECTION("ASCII")
    {
        input_name = "job.gcode";
    }
    SECTION("Binary")
    {
        input_name = "job.bgcode";
    }
    {
        App::InitParams params = make_slice_params(temp_dir.path(), sliced_dir / input_name);
        params.config_options.push_back(make_option("output_filename_format", input_name));
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
        REQUIRE(list_file_names(sliced_dir) == std::vector<std::string>{input_name});
    }
    const fs::path output_path = temp_dir.path() / "post-processed.gcode";

    App::InitParams params;
    params.misc.plugin_dirs = {plugins_dir().string()};
    App::PluginPostProcessActionParams action{
        .plugin      = "org.test.cli.marker",
        .params      = {{"text", "DEBUG_MARKER"}, {"warn", "DEBUG_WARNING"}},
        .input_path  = (sliced_dir / input_name).string(),
        .output_path = output_path.string(),
    };
    params.action.subcommand_action = action;

    const StreamOutput errors{boost::nowide::cerr};
    const int exit_code = App::CLI::run(params);
    INFO(errors.text());
    REQUIRE(exit_code == EXIT_SUCCESS);
    CHECK(contains(errors.text(), "DEBUG_WARNING"));

    const std::string input  = App::CLI::read_gcode_text((sliced_dir / input_name).string());
    const std::string output = read_file(output_path);
    CHECK_FALSE(output.starts_with("GCDE"));
    // The header of the file stays first, the configuration block last: neither is the body.
    CHECK(output.starts_with(input.substr(0, input.find('\n') + 1)));
    CHECK_FALSE(output.starts_with("; DEBUG_MARKER header"));
    CHECK(position(output, "; DEBUG_MARKER header") < position(output, ";LAYER_CHANGE"));
    // The layer of the first layer change is derived from the tags.
    CHECK(position(output, ";LAYER_CHANGE") < position(output, "; DEBUG_MARKER body layer 0"));
    // Everything else is kept.
    CHECK(output.size() > input.size());
    CHECK(contains(output, "; prusaslicer_config = end"));
}

TEST_CASE("plugin post-process fails for invalid arguments", "[cli][post_processor][timeout]")
{
    const ScopedTempDir temp_dir;
    const fs::path input_path  = temp_dir.path() / "job.gcode";
    const fs::path output_path = temp_dir.path() / "post-processed.gcode";
    write_file(input_path, ";LAYER_CHANGE\n;Z:0.2\nG1 X1 Y1\n");

    App::PluginPostProcessActionParams action{
        .plugin      = "org.test.cli.marker",
        .params      = {},
        .input_path  = input_path.string(),
        .output_path = output_path.string(),
    };
    std::string expected_error;
    SECTION("An unknown plugin")
    {
        action.plugin  = "org.test.cli.missing";
        expected_error = "org.test.cli.missing";
    }
    SECTION("An unknown parameter")
    {
        action.params  = {{"colour", "red"}};
        expected_error = "has no parameter colour";
    }
    SECTION("A parameter of the wrong type")
    {
        action.params  = {{"abort", "maybe"}};
        expected_error = "true, false, 1 or 0";
    }
    SECTION("A binary output")
    {
        action.output_path = (temp_dir.path() / "post-processed.bgcode").string();
        expected_error     = "ASCII";
    }
    SECTION("A failing post-processor")
    {
        action.plugin  = "org.test.cli.failing";
        expected_error = "The command line test post-processor failed.";
    }

    App::InitParams params;
    params.misc.plugin_dirs         = {plugins_dir().string()};
    params.action.subcommand_action = action;

    const StreamOutput errors{boost::nowide::cerr};
    CHECK(App::CLI::run(params) == EXIT_FAILURE);
    INFO(errors.text());
    CHECK(contains(errors.text(), expected_error));
    CHECK_FALSE(fs::exists(output_path));
    CHECK_FALSE(fs::exists(temp_dir.path() / "post-processed.bgcode"));
}

TEST_CASE(
    "plugin init creates a bundle of a G-code post-processor",
    "[cli][post_processor][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path plugins = temp_dir.path() / "plugins";
    fs::create_directories(plugins);

    App::InitParams init_params;
    init_params.action.subcommand_action = App::PluginInitActionParams{
        .type        = "gcode.post_processor",
        .dest_path   = plugins.string(),
        .id          = "org.test.init",
        .name        = "Init test",
        .author      = "test",
        .description = "A post-processor made by plugin init",
        .license     = "BSD-3-Clause",
        .force       = false,
    };
    {
        const StreamOutput output{boost::nowide::cout};
        REQUIRE(App::CLI::run(init_params) == EXIT_SUCCESS);
    }
    REQUIRE(
        list_file_names(plugins / "org.test.init")
        == std::vector<std::string>{"layer_comment.lua", "manifest.json"}
    );

    // The new post-processor runs as it is.
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir);
    App::InitParams params  = make_slice_params(temp_dir.path(), output_dir / "job.gcode");
    params.misc.plugin_dirs = {plugins.string()};
    add_print_post_processor(params, "org.test.init.layer_comment");
    const StreamOutput errors{boost::nowide::cerr};
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    INFO(errors.text());
    const std::string gcode = read_file(output_dir / "job.gcode");
    CHECK(position(gcode, ";LAYER_CHANGE") < position(gcode, "(layer 0)"));
}

TEST_CASE("CLI warns about a plugin directory without bundles", "[cli][post_processor]")
{
    const ScopedTempDir temp_dir;
    const App::CLI::ScannedPostProcessors scanned =
        App::CLI::scan_post_processors({temp_dir.path().string(), plugins_dir().string()});
    REQUIRE(scanned.warnings.size() == 1);
    CHECK(contains(scanned.warnings.front(), "No plugin bundle was found"));
    CHECK(contains(scanned.warnings.front(), temp_dir.path().string()));
    CHECK(scanned.resolver->installed_version("org.test.cli.marker").has_value());
    CHECK_FALSE(scanned.resolver->installed_version("org.test.cli.missing").has_value());
}

TEST_CASE(
    "CLI warns that a bundle given by --plugin-dir replaces an installed copy",
    "[cli][post_processor]"
)
{
    // Newer and older than the given copy (1.0.0), which is used in both cases (D28).
    const std::string installed_version = GENERATE(as<std::string>{}, "2.0.0", "0.5.0");
    INFO(installed_version);

    const ScopedTempDir temp_dir;
    const fs::path installed = temp_dir.path() / "lua" / "org.test.cli";
    fs::create_directories(installed);
    for (const fs::directory_entry& entry : fs::directory_iterator{bundle_dir()}) {
        fs::copy_file(entry.path(), installed / entry.path().filename());
    }
    nlohmann::json manifest = nlohmann::json::parse(read_file(installed / "manifest.json"));
    manifest["version"]     = installed_version;
    write_file(installed / "manifest.json", manifest.dump());

    const std::string previous_data_dir{data_dir()};
    set_data_dir(temp_dir.path().string());
    const App::CLI::ScannedPostProcessors scanned =
        App::CLI::scan_post_processors({plugins_dir().string()});
    set_data_dir(previous_data_dir);

    REQUIRE(scanned.warnings.size() == 1);
    const std::string& warning = scanned.warnings.front();
    CHECK(contains(warning, installed.string() + " " + installed_version + " is not used"));
    CHECK(contains(warning, bundle_dir().string() + " 1.0.0 given by --plugin-dir is used"));
    const std::optional<Semver> used = scanned.resolver->installed_version("org.test.cli.marker");
    REQUIRE(used.has_value());
    CHECK(used->to_string() == "1.0.0");
}

TEST_CASE("The entries of a list of post-processors are completed", "[cli][post_processor]")
{
    const App::CLI::ScannedPostProcessors scanned =
        App::CLI::scan_post_processors({plugins_dir().string()});
    const std::string json_entry{R"({"plugin":"org.other.x","version":"2.0.0","enabled":false})"};
    const std::string invalid_json{R"({"plugin":)"};

    const auto entries = App::CLI::expand_post_processor_entries(
        {"org.test.cli.marker", "org.test.cli.failing@0.9.0", json_entry, invalid_json},
        *scanned.resolver
    );
    REQUIRE(entries.has_value());
    CHECK(
        entries.value()
        == std::vector<std::string>{
            R"({"plugin":"org.test.cli.marker","version":"1.0.0","enabled":true,"params":{}})",
            R"({"plugin":"org.test.cli.failing","version":"0.9.0","enabled":true,"params":{}})",
            json_entry,
            invalid_json,
        }
    );

    const auto missing =
        App::CLI::expand_post_processor_entries({"org.test.cli.missing"}, *scanned.resolver);
    REQUIRE_FALSE(missing.has_value());
    CHECK(contains(missing.error(), "org.test.cli.missing@<version>"));

    const auto invalid = App::CLI::expand_post_processor_entries({"marker"}, *scanned.resolver);
    CHECK_FALSE(invalid.has_value());
}

TEST_CASE(
    "The output renamed by a post-processor is decided by the name rules",
    "[cli][post_processor]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path planned = temp_dir.path() / "job.gcode";
    const fs::path renamed = temp_dir.path() / "renamed.gcode";
    std::vector<std::string> warnings;

    SECTION("--output naming the file wins with a warning")
    {
        const auto result = App::CLI::decide_renamed_output(planned, renamed, true, {}, warnings);
        REQUIRE(result.has_value());
        CHECK(result.value() == planned);
        REQUIRE(warnings.size() == 1);
        CHECK(contains(warnings.front(), "renamed.gcode"));
    }
    SECTION("Otherwise the renamed file is written")
    {
        const auto result = App::CLI::decide_renamed_output(
            planned,
            renamed,
            false,
            {temp_dir.path() / "other.gcode"},
            warnings
        );
        REQUIRE(result.has_value());
        CHECK(result.value() == renamed);
        CHECK(warnings.empty());
    }
    SECTION("Unless it is the output of another bed")
    {
        const auto result = App::CLI::decide_renamed_output(
            planned,
            renamed,
            false,
            {temp_dir.path() / "." / "renamed.gcode"},
            warnings
        );
        REQUIRE_FALSE(result.has_value());
        CHECK(contains(result.error(), "output of another bed"));
    }
    SECTION("Or it cannot be created")
    {
        const auto result = App::CLI::decide_renamed_output(
            planned,
            temp_dir.path() / "missing-dir" / "renamed.gcode",
            false,
            {},
            warnings
        );
        REQUIRE_FALSE(result.has_value());
        CHECK(contains(result.error(), "cannot be created"));
    }
}

TEST_CASE("The parameters of plugin post-process are read strictly", "[cli][post_processor]")
{
    const App::Lua::PluginParamDefs defs{
        {.name = "flag", .label = "Flag", .type = "bool"},
        {.name = "count", .label = "Count", .type = "int"},
        {.name = "width", .label = "Width", .type = "float"},
        {.name = "text", .label = "Text", .type = "string"},
        {.name = "mode", .label = "Mode", .type = "string", .allowed_values = {"fast", "slow"}},
        {.name = "face", .label = "Font", .type = "font"},
    };

    SECTION("Valid values")
    {
        const auto params = App::CLI::parse_post_processor_params(
            defs,
            {{"flag", "1"}, {"count", "-3"}, {"width", "0.45"}, {"text", "a=b"}, {"mode", "slow"}}
        );
        REQUIRE(params.has_value());
        CHECK(std::get<bool>(params->at("flag")));
        CHECK(std::get<int>(params->at("count")) == -3);
        CHECK(std::get<double>(params->at("width")) == 0.45);
        CHECK(std::get<std::string>(params->at("text")) == "a=b");
        CHECK(std::get<std::string>(params->at("mode")) == "slow");
    }

    SECTION("Invalid values")
    {
        const std::vector<std::pair<std::string, std::string>> given = GENERATE(
            std::vector<std::pair<std::string, std::string>>{{"flag", "yes"}},
            std::vector<std::pair<std::string, std::string>>{{"count", "1.5"}},
            std::vector<std::pair<std::string, std::string>>{{"count", ""}},
            std::vector<std::pair<std::string, std::string>>{{"count", "99999999999"}},
            std::vector<std::pair<std::string, std::string>>{{"width", "1mm"}},
            std::vector<std::pair<std::string, std::string>>{{"width", "inf"}},
            std::vector<std::pair<std::string, std::string>>{{"mode", "medium"}},
            std::vector<std::pair<std::string, std::string>>{{"face", "Arial"}},
            std::vector<std::pair<std::string, std::string>>{{"unknown", "1"}},
            std::vector<std::pair<std::string, std::string>>{{"count", "1"}, {"count", "2"}}
        );
        INFO(given.front().first << "=" << given.front().second);
        CHECK_FALSE(App::CLI::parse_post_processor_params(defs, given).has_value());
    }
}

TEST_CASE(
    "plugin post-process runs the shipped sample pause at height",
    "[cli][post_processor][samples][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path sliced_dir = temp_dir.path() / "sliced";
    fs::create_directories(sliced_dir);
    {
        App::InitParams params = make_slice_params(temp_dir.path(), sliced_dir / "job.gcode");
        params.config_options.push_back(make_option("output_filename_format", "job.gcode"));
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    }
    const fs::path output_path = temp_dir.path() / "paused.gcode";

    // The bundle is shipped: no --plugin-dir. Without the placeholder parser of the slicing, the
    // sample replaces the variables of its message itself.
    App::InitParams params;
    params.action.subcommand_action = App::PluginPostProcessActionParams{
        .plugin      = "com.prusa3d.slicer.postprocessors.pause_at_height",
        .params      = {{"height", "1"}, {"message", "Layer {layer_num} at {layer_z} mm"}},
        .input_path  = (sliced_dir / "job.gcode").string(),
        .output_path = output_path.string(),
    };
    const StreamOutput errors{boost::nowide::cerr};
    const int exit_code = App::CLI::run(params);
    INFO(errors.text());
    REQUIRE(exit_code == EXIT_SUCCESS);

    const std::string output = read_file(output_path);
    const std::size_t pause  = position(output, "\n;PAUSE_PRINT\n");
    CHECK(output.find("\n;PAUSE_PRINT\n", pause + 1) == std::string::npos);
    CHECK(position(output, ";LAYER_CHANGE") < pause);
    const std::size_t message = position(output, "\nM117 Layer ");
    CHECK(message > pause);
    const std::string line    = output.substr(message + 1, output.find('\n', message + 1) - message - 1);
    INFO(line);
    CHECK(std::regex_match(line, std::regex{R"(M117 Layer [1-9][0-9]* at 1\.[0-9]+ mm)"}));
}

TEST_CASE(
    "CLI numbers the exports with the shipped sample rename with counter",
    "[cli][post_processor][samples][timeout]"
)
{
    const ScopedTempDir temp_dir;
    const fs::path input_dir  = temp_dir.path() / "in";
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(input_dir);
    fs::create_directories(output_dir);

    const auto export_cube = [&]
    {
        App::InitParams params = make_slice_params(input_dir, output_dir);
        params.config_options.push_back(make_option("output_filename_format", "cube.gcode"));
        add_print_post_processor(params, "com.prusa3d.slicer.postprocessors.rename_counter");
        REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
    };
    // The counter is kept in the store of the bundle, in the data directory of the tests: read
    // its value from the first name.
    export_cube();
    const std::vector<std::string> first = list_file_names(output_dir);
    REQUIRE(first.size() == 1);
    std::smatch match;
    REQUIRE(std::regex_match(first.front(), match, std::regex{R"(cube_(\d{4})\.gcode)"}));
    const int count = std::stoi(match[1].str());

    export_cube();
    std::vector<std::string> names = list_file_names(output_dir);
    std::vector<std::string> expected{
        first.front(),
        fmt::format("cube_{:04}.gcode", count + 1),
    };
    std::ranges::sort(names);
    std::ranges::sort(expected);
    CHECK(names == expected);
}
