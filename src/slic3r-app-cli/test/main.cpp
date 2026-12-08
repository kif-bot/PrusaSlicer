#include <catch2/catch_session.hpp>

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Log.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/filesystem.hpp>

#include <memory>
#include <utility>

int main(int argc, char* argv[])
{
    Slic3r::init_logging();
    Slic3r::set_log_level(Slic3r::LogLevel::Critical);
    boost::nowide::nowide_filesystem();

    // The CLI loads the preset bundle from resources_dir()/presets.
    Slic3r::set_resources_dir(CLI_TEST_RESOURCES_DIR);

    const boost::filesystem::path test_data_dir = boost::filesystem::temp_directory_path()
        / boost::filesystem::unique_path("slic3r-cli-tests-%%%%-%%%%");

    Slic3r::App::InitParams path_init_params;
    path_init_params.misc.datadir = test_data_dir.string();
    Slic3r::App::init_paths(path_init_params);
    Slic3r::set_cache_dir((test_data_dir / "cache").string());
    // As the launcher, which runs the CLI: the scene that renders the thumbnails observes it. The
    // settings are created before the services, which save them when they are destroyed at exit:
    // the definitions the settings refer to, created with them, are destroyed after the services.
    // Remove the ordering with the fix of #632, which saves the settings before the exit.
    std::unique_ptr<Slic3r::App::AppConfig> app_config =
        Slic3r::App::AppConfig::create_app_config();
    Slic3r::App::AppServices::instance().set_app_config(std::move(app_config));

    const int result = Catch::Session().run(argc, argv);

    boost::system::error_code cleanup_error;
    boost::filesystem::remove_all(test_data_dir, cleanup_error);

    return result;
}
