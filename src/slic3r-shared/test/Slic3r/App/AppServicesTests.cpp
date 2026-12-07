#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"

#include <boost/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>

namespace fs = boost::filesystem;
using Slic3r::App::AppConfig;
using Slic3r::App::AppServices;

TEST_CASE("Shutting down the services saves the settings and releases them", "[AppServices]")
{
    const fs::path dir = fs::temp_directory_path() / fs::unique_path("app-services-%%%%-%%%%");
    fs::create_directories(dir);
    const std::string settings = (dir / "PrusaSlicer.json").string();
    {
        std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config(settings);
        REQUIRE(first_start->save());
    }

    AppServices& services = AppServices::instance();
    services.set_app_config(AppConfig::create_app_config(settings));
    services.app_config().set<bool>("show_splash_screen", false);
    // As the entry points do before they return: static destruction must find nothing to save.
    services.shutdown();
    // A further call, or one without settings, does nothing.
    services.shutdown();

    CHECK_FALSE(AppConfig::create_app_config(settings)->get<bool>("show_splash_screen"));

    boost::system::error_code ignored;
    fs::remove_all(dir, ignored);
}
