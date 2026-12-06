#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Init.hpp"

#include <optional>
#include <string>

#include <boost/nowide/cstdlib.hpp>

using Slic3r::LogLevel;
using Slic3r::App::InitParams;
using Slic3r::App::startup_log_level;

namespace {

/**
 * @brief Sets SLIC3R_LOGLEVEL (or removes it) for the scope and restores the previous value.
 */
class ScopedLogLevelEnv final
{
public:
    explicit ScopedLogLevelEnv(const std::optional<std::string>& value)
    {
        if (const char* previous = boost::nowide::getenv(name)) {
            m_previous = previous;
        }
        set(value);
    }

    ~ScopedLogLevelEnv()
    {
        set(m_previous);
    }

    ScopedLogLevelEnv(const ScopedLogLevelEnv&)            = delete;
    ScopedLogLevelEnv& operator=(const ScopedLogLevelEnv&) = delete;

private:
    static constexpr const char* name = "SLIC3R_LOGLEVEL";

    static void set(const std::optional<std::string>& value)
    {
        if (value.has_value()) {
            boost::nowide::setenv(name, value->c_str(), 1);
        } else {
            boost::nowide::unsetenv(name);
        }
    }

    std::optional<std::string> m_previous;
};

constexpr LogLevel desktop_default =
#ifdef NDEBUG
    LogLevel::Info;
#else
    LogLevel::Trace;
#endif

InitParams desktop_params()
{
    return InitParams{};
}

InitParams gcode_viewer_params()
{
    InitParams params;
    params.action.gcode_viewer = true;
    return params;
}

InitParams cli_params()
{
    InitParams params;
    params.action.export_gcode = true;
    return params;
}

} // namespace

TEST_CASE("Startup log level defaults depend on the application", "[log]")
{
    const ScopedLogLevelEnv env{std::nullopt};

    CHECK(desktop_params().action.runs_desktop_app());
    CHECK(gcode_viewer_params().action.runs_desktop_app());
    CHECK_FALSE(cli_params().action.runs_desktop_app());

    CHECK(startup_log_level(desktop_params()) == desktop_default);
    CHECK(startup_log_level(gcode_viewer_params()) == desktop_default);
    CHECK(startup_log_level(cli_params()) == LogLevel::Error);
}

TEST_CASE("--loglevel overrides the startup log level", "[log]")
{
    const ScopedLogLevelEnv env{std::string{"4"}};

    InitParams desktop    = desktop_params();
    desktop.misc.loglevel = LogLevel::Critical;
    CHECK(startup_log_level(desktop) == LogLevel::Critical);

    InitParams cli    = cli_params();
    cli.misc.loglevel = LogLevel::Info;
    CHECK(startup_log_level(cli) == LogLevel::Info);
}

TEST_CASE("SLIC3R_LOGLEVEL overrides the default startup log level", "[log]")
{
    {
        const ScopedLogLevelEnv env{std::string{"2"}};
        CHECK(startup_log_level(desktop_params()) == LogLevel::Warning);
        CHECK(startup_log_level(cli_params()) == LogLevel::Warning);
    }
    {
        const ScopedLogLevelEnv env{std::string{"5"}};
        CHECK(startup_log_level(cli_params()) == LogLevel::Trace);
    }
    {
        // An invalid value is reported and ignored.
        const ScopedLogLevelEnv env{std::string{"verbose"}};
        CHECK(startup_log_level(desktop_params()) == desktop_default);
        CHECK(startup_log_level(cli_params()) == LogLevel::Error);
    }
}
