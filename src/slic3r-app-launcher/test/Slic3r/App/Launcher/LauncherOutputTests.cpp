#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <future>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/process.hpp>

#include <nlohmann/json.hpp>

namespace fs = boost::filesystem;
namespace bp = boost::process;

namespace {

/**
 * @brief Unique temporary directory removed at the end of the scope.
 */
class ScopedTempDir final
{
public:
    ScopedTempDir() :
        m_path(fs::temp_directory_path() / fs::unique_path("slic3r-launcher-tests-%%%%-%%%%"))
    {
        fs::create_directories(m_path);
    }

    ~ScopedTempDir()
    {
        boost::system::error_code ec;
        fs::remove_all(m_path, ec);
    }

    ScopedTempDir(const ScopedTempDir&)            = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    [[nodiscard]] const fs::path& path() const
    {
        return m_path;
    }

private:
    fs::path m_path;
};

struct LauncherOutput
{
    int exit_code{-1};
    std::string out;
    std::string err;
};

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

/**
 * @brief Runs the launcher executable with @p arguments and captures both output streams.
 *
 * The data directory and the user directories point into @p home, so that the run neither reads
 * nor writes the profile of the user running the tests. SLIC3R_LOGLEVEL is set to
 * @p env_log_level, or removed. @p config_home overrides XDG_CONFIG_HOME, which holds the log file.
 */
LauncherOutput run_launcher(
    const fs::path& home,
    std::vector<std::string> arguments,
    const fs::path& config_home                     = {},
    const std::optional<std::string>& env_log_level = std::nullopt
)
{
    arguments.insert(arguments.begin(), {"--datadir", (home / "datadir").string()});

    bp::environment environment = boost::this_process::environment();
    environment.erase("SLIC3R_LOGLEVEL");
    if (env_log_level.has_value()) {
        environment["SLIC3R_LOGLEVEL"] = *env_log_level;
    }
    environment["HOME"]            = home.string();
    environment["XDG_CACHE_HOME"]  = home.string();
    environment["XDG_CONFIG_HOME"] = config_home.empty() ? home.string() : config_home.string();

    const fs::path out_path = home / "stdout.txt";
    const fs::path err_path = home / "stderr.txt";
    LauncherOutput output;
    output.exit_code = bp::system(
        bp::exe  = fs::path{LAUNCHER_EXECUTABLE},
        bp::args = arguments,
        bp::std_out > out_path,
        bp::std_err > err_path,
        bp::std_in < bp::null,
        environment
    );
    output.out = read_file(out_path);
    output.err = read_file(err_path);
    return output;
}

/**
 * @brief Whether @p text contains a line written by the logger, e.g. "[...] [info] Platform: ...",
 * at one of the @p levels (a regular expression alternative).
 */
bool contains_log_line(
    const std::string& text,
    const std::string& levels = "trace|debug|info|warning|error|critical"
)
{
    const std::regex log_line{
        R"((^|\n)\[[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9:.]+\] \[()" + levels + R"()\] )"
    };
    return std::regex_search(text, log_line);
}

/**
 * @brief Whether @p text contains a log line below the error level.
 */
bool contains_log_line_below_error(const std::string& text)
{
    return contains_log_line(text, "trace|debug|info|warning");
}

fs::path write_cube_stl(const fs::path& directory)
{
    const fs::path path = directory / "cube.stl";
    boost::nowide::ofstream file(path.string());
    file << "solid cube\n";
    const auto facet = [&file](const char* a, const char* b, const char* c)
    {
        file << "facet normal 0 0 0\nouter loop\n";
        for (const char* vertex : {a, b, c}) {
            file << "vertex " << vertex << "\n";
        }
        file << "endloop\nendfacet\n";
    };
    // Two triangles per face of a 20 mm cube, counter-clockwise seen from outside.
    facet("0 0 0", "0 20 0", "20 20 0");
    facet("0 0 0", "20 20 0", "20 0 0");
    facet("0 0 20", "20 0 20", "20 20 20");
    facet("0 0 20", "20 20 20", "0 20 20");
    facet("0 0 0", "20 0 0", "20 0 20");
    facet("0 0 0", "20 0 20", "0 0 20");
    facet("0 20 0", "0 20 20", "20 20 20");
    facet("0 20 0", "20 20 20", "20 20 0");
    facet("0 0 0", "0 0 20", "0 20 20");
    facet("0 0 0", "0 20 20", "0 20 0");
    facet("20 0 0", "20 20 0", "20 20 20");
    facet("20 0 0", "20 20 20", "20 0 20");
    file << "endsolid cube\n";
    return path;
}

} // namespace

TEST_CASE("Launcher writes log lines to stderr, not to stdout", "[launcher][log]")
{
    const ScopedTempDir home;
    const fs::path cube = write_cube_stl(home.path());

    SECTION("--info at the info log level")
    {
        const LauncherOutput output =
            run_launcher(home.path(), {"--loglevel", "3", "--info", cube.string()});
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK_FALSE(output.out.empty());
        CHECK_FALSE(contains_log_line(output.out));
        // The log lines are still written, to stderr.
        CHECK(contains_log_line(output.err));
    }

    SECTION("--query-printer-models prints JSON only")
    {
        const LauncherOutput output = run_launcher(home.path(), {"--query-printer-models"});
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK_FALSE(contains_log_line(output.out));
        CHECK(nlohmann::json::accept(output.out));
    }
}

TEST_CASE("Launcher with --loglevel 0 writes no log line", "[launcher][log]")
{
    const ScopedTempDir home;
    const fs::path cube = write_cube_stl(home.path());

    const LauncherOutput output =
        run_launcher(home.path(), {"--loglevel", "0", "--info", cube.string()});
    INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
    CHECK(output.exit_code == 0);
    CHECK_FALSE(output.out.empty());
    CHECK_FALSE(contains_log_line(output.out));
    CHECK_FALSE(contains_log_line(output.err));
}

TEST_CASE("Launcher keeps stdout clean when the log file cannot be opened", "[launcher][log]")
{
    const ScopedTempDir home;
    const fs::path cube = write_cube_stl(home.path());

    // A regular file in place of the configuration folder makes opening the log file fail. The
    // data directory given by --datadir stays usable.
    const fs::path config_home = home.path() / "not-a-folder";
    {
        boost::nowide::ofstream file(config_home.string());
        file << "not a folder";
    }
    REQUIRE(fs::is_regular_file(config_home));

    SECTION("The failure is logged to stderr")
    {
        const LauncherOutput output =
            run_launcher(home.path(), {"--query-printer-models"}, config_home);
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK_FALSE(contains_log_line(output.out));
        CHECK(nlohmann::json::accept(output.out));
        // spdlog reports "Failed opening file <path> for writing".
        CHECK(output.err.find("Failed opening file") != std::string::npos);
        CHECK(output.err.find("log.txt") != std::string::npos);
    }

    SECTION("--loglevel 0 suppresses the failure")
    {
        const LauncherOutput output =
            run_launcher(home.path(), {"--loglevel", "0", "--info", cube.string()}, config_home);
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK_FALSE(output.out.empty());
        CHECK_FALSE(contains_log_line(output.out));
        CHECK_FALSE(contains_log_line(output.err));
    }
}

TEST_CASE("Launcher command line logs errors only by default", "[launcher][log]")
{
    const ScopedTempDir home;
    const fs::path cube = write_cube_stl(home.path());

    SECTION("Default")
    {
        const LauncherOutput output = run_launcher(home.path(), {"--info", cube.string()});
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK_FALSE(contains_log_line(output.out));
        CHECK_FALSE(contains_log_line_below_error(output.err));
    }

    SECTION("--loglevel 3 logs info")
    {
        const LauncherOutput output =
            run_launcher(home.path(), {"--loglevel", "3", "--info", cube.string()});
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK(contains_log_line(output.err, "info"));
    }

    SECTION("SLIC3R_LOGLEVEL=3 logs info")
    {
        const LauncherOutput output =
            run_launcher(home.path(), {"--info", cube.string()}, {}, std::string{"3"});
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK(contains_log_line(output.err, "info"));
    }

    SECTION("--loglevel overrides SLIC3R_LOGLEVEL")
    {
        const LauncherOutput output = run_launcher(
            home.path(),
            {"--loglevel", "1", "--info", cube.string()},
            {},
            std::string{"3"}
        );
        INFO("stdout:\n" << output.out << "\nstderr:\n" << output.err);
        CHECK(output.exit_code == 0);
        CHECK_FALSE(contains_log_line_below_error(output.err));
    }
}

namespace {

/**
 * @brief The profiles of an SLA printer, as the launcher lists them.
 */
struct SlaProfiles
{
    std::string printer;
    std::string print;
    std::string material;
};

/**
 * @brief Returns the profiles of the first SLA printer the launcher lists, with its first print
 * profile having a material.
 */
SlaProfiles find_sla_profiles(const fs::path& home)
{
    const fs::path models_path = home / "models.json";
    const LauncherOutput models =
        run_launcher(home, {"--query-printer-models", "--output", models_path.string()});
    INFO("stderr:\n" << models.err);
    REQUIRE(models.exit_code == 0);
    SlaProfiles result;
    const nlohmann::json printer_models = nlohmann::json::parse(read_file(models_path));
    for (const nlohmann::json& model : printer_models.at("printer_models")) {
        if (model.at("technology") == "SLA" && !model.at("printer_profiles").empty()) {
            result.printer = model.at("printer_profiles").front().at("name").get<std::string>();
            break;
        }
    }
    REQUIRE_FALSE(result.printer.empty());

    const fs::path profiles_path  = home / "profiles.json";
    const LauncherOutput profiles = run_launcher(
        home,
        {"--query-print-tool-filament-profiles",
         "--printer-profile",
         result.printer,
         "--output",
         profiles_path.string()}
    );
    INFO("stderr:\n" << profiles.err);
    REQUIRE(profiles.exit_code == 0);
    const nlohmann::json print_profiles = nlohmann::json::parse(read_file(profiles_path));
    for (const nlohmann::json& print : print_profiles.at("print_profiles")) {
        if (!print.at("sla_material_profiles").empty()) {
            result.print    = print.at("name").get<std::string>();
            result.material = print.at("sla_material_profiles").front().get<std::string>();
            break;
        }
    }
    REQUIRE_FALSE(result.print.empty());
    return result;
}

} // namespace

TEST_CASE("Launcher names the SLA archive by --output-filename-format", "[launcher][sla]")
{
    const ScopedTempDir home;
    const fs::path cube            = write_cube_stl(home.path());
    const SlaProfiles sla_profiles = find_sla_profiles(home.path());

    // An SLA project, its output filename format stored in it.
    const fs::path project_path  = home.path() / "resin.3mf";
    const LauncherOutput project = run_launcher(
        home.path(),
        {cube.string(),
         "--printer-profile",
         sla_profiles.printer,
         "--print-profile",
         sla_profiles.print,
         "--material-profile",
         sla_profiles.material,
         "--export-3mf",
         "--output",
         project_path.string()}
    );
    INFO("stderr:\n" << project.err);
    REQUIRE(project.exit_code == 0);
    REQUIRE(fs::is_regular_file(project_path));

    const fs::path output_dir = home.path() / "out";
    fs::create_directories(output_dir);
    const LauncherOutput output = run_launcher(
        home.path(),
        {project_path.string(),
         "--export-sla",
         "--output-filename-format",
         "{input_filename_base}_given.sl1",
         "--output",
         output_dir.string()}
    );
    INFO("stderr:\n" << output.err);
    CHECK(output.exit_code == 0);
    std::vector<std::string> names;
    for (const fs::directory_entry& entry : fs::directory_iterator(output_dir)) {
        names.push_back(entry.path().filename().string());
    }
    CHECK(names == std::vector<std::string>{"resin_given.sl1"});
}

TEST_CASE("Launcher checks a configuration value before a query", "[launcher]")
{
    const ScopedTempDir home;
    const fs::path models_path = home.path() / "models.json";
    // A query has no printers, the value is checked as a whole as before.
    const LauncherOutput output = run_launcher(
        home.path(),
        {"--query-printer-models",
         "--gcode-flavor",
         "typo:klipper",
         "--output",
         models_path.string()}
    );
    INFO("stderr:\n" << output.err);
    CHECK(output.exit_code == 105);
    CHECK(output.err.find("--gcode-flavor") != std::string::npos);
    CHECK_FALSE(fs::exists(models_path));

    // A number given twice, the occurrences make one value as before.
    const LauncherOutput twice = run_launcher(
        home.path(),
        {"--query-printer-models",
         "--layer-height",
         "0.2",
         "--layer-height",
         "0.3",
         "--output",
         models_path.string()}
    );
    INFO("stderr:\n" << twice.err);
    CHECK(twice.exit_code == 114);
    CHECK(twice.err.find("--layer-height: At Most 1 required but received 2") != std::string::npos);
    CHECK_FALSE(fs::exists(models_path));
}

TEST_CASE("Launcher saves the settings before it exits", "[launcher][settings]")
{
    // A new data directory: the settings are written at the first exit.
    ScopedTempDir home;
    const fs::path settings = home.path() / "datadir" / "shared_runtime" / "PrusaSlicer.json";

    SECTION("after a successful command")
    {
        const fs::path cube         = write_cube_stl(home.path());
        const LauncherOutput output = run_launcher(home.path(), {"--info", cube.string()});
        CHECK(output.exit_code == 0);
        CHECK(nlohmann::json::parse(read_file(settings), nullptr, false).is_object());
    }

    SECTION("after a command which fails")
    {
        const fs::path missing      = home.path() / "missing.stl";
        const LauncherOutput output = run_launcher(home.path(), {"--info", missing.string()});
        // The failure the command line reports, not a crash after it.
        CHECK(output.exit_code == EXIT_FAILURE);
        CHECK(output.err.find("No such file: " + missing.string()) != std::string::npos);
        CHECK(nlohmann::json::parse(read_file(settings), nullptr, false).is_object());
    }
}

namespace {

/**
 * @brief The lines of the G-code at @p path without comments and without empty lines.
 */
std::vector<std::string> gcode_without_comments(const fs::path& path)
{
    std::vector<std::string> lines;
    std::istringstream gcode{read_file(path)};
    for (std::string line; std::getline(gcode, line);) {
        line = line.substr(0, line.find(';'));
        while (!line.empty() && (line.back() == ' ' || line.back() == '\r')) {
            line.pop_back();
        }
        if (!line.empty()) {
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

} // namespace

TEST_CASE(
    "Launcher slices the same input to the same G-code in every run",
    "[launcher][determinism]"
)
{
    // Parts of the slicing run in parallel. A result that depends on the thread scheduling, or on
    // which thread first reaches some code, shows as G-code differing between the runs. Each run is
    // a new process, so that no state is carried from one run to the next.
    const fs::path model = fs::path{LAUNCHER_TEST_DATA_DIR} / "overhang.obj";
    for (const std::string style : {"grid", "snug"}) {
        DYNAMIC_SECTION("Support style " << style)
        {
            constexpr size_t runs = 6;
            std::vector<ScopedTempDir> homes(runs);
            std::vector<std::future<LauncherOutput>> outputs;
            for (const ScopedTempDir& home : homes) {
                outputs.push_back(
                    std::async(
                        std::launch::async,
                        [&home, &model, &style]
                        {
                            return run_launcher(
                                home.path(),
                                {model.string(),
                                 "--support-material",
                                 "everywhere",
                                 "--support-material-style",
                                 style,
                                 "--export-gcode",
                                 "--output",
                                 (home.path() / "out.gcode").string()}
                            );
                        }
                    )
                );
            }
            std::vector<std::vector<std::string>> gcodes;
            for (size_t run = 0; run < runs; ++run) {
                const LauncherOutput output = outputs[run].get();
                INFO("run " << run << " stderr:\n" << output.err);
                REQUIRE(output.exit_code == 0);
                gcodes.push_back(gcode_without_comments(homes[run].path() / "out.gcode"));
            }
            REQUIRE_FALSE(gcodes.front().empty());
            for (size_t run = 1; run < runs; ++run) {
                const auto [first, other] = std::mismatch(
                    gcodes.front().begin(),
                    gcodes.front().end(),
                    gcodes[run].begin(),
                    gcodes[run].end()
                );
                INFO(
                    "run "
                    << run
                    << " differs from run 0 first at G-code line "
                    << (first - gcodes.front().begin())
                    << " of "
                    << gcodes.front().size()
                );
                CHECK((first == gcodes.front().end() && other == gcodes[run].end()));
            }
        }
    }
}
