#include <catch2/catch_test_macros.hpp>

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
