#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"

#include <boost/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>

namespace fs = boost::filesystem;
using Slic3r::App::AppConfig;
using Slic3r::App::AppServices;

TEST_CASE(
    "Saving the settings before the exit saves what changed and keeps the settings",
    "[AppServices]"
)
{
    const fs::path dir = fs::temp_directory_path() / fs::unique_path("app-services-%%%%-%%%%");
    fs::create_directories(dir);
    const fs::path settings = dir / "PrusaSlicer.json";
    {
        std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config(settings.string());
        REQUIRE(first_start->save());
    }

    AppServices& services = AppServices::instance();
    services.set_app_config(AppConfig::create_app_config(settings.string()));
    services.app_config().set<bool>("show_splash_screen", false);
    services.save_before_exit();
    CHECK_FALSE(AppConfig::create_app_config(settings.string())->get<bool>("show_splash_screen"));

    // The settings stay for the code which still runs before the exit.
    CHECK_FALSE(services.app_config().get<bool>("show_splash_screen"));

    // A further call writes nothing when nothing changed since.
    fs::remove(settings);
    services.save_before_exit();
    CHECK_FALSE(fs::exists(settings));

    // A change made after the first call is saved by the next one.
    services.app_config().set<bool>("restore_win_position", false);
    services.save_before_exit();
    const std::unique_ptr<AppConfig> saved = AppConfig::create_app_config(settings.string());
    CHECK_FALSE(saved->get<bool>("show_splash_screen"));
    CHECK_FALSE(saved->get<bool>("restore_win_position"));

    // The settings stay installed in this test process: they are not saved during its static
    // destruction, as ~AppConfig() does not save, and no other test uses them.
    boost::system::error_code ignored;
    fs::remove_all(dir, ignored);
}
