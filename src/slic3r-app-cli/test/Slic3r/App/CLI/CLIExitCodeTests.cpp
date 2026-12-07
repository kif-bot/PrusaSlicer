#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Directories.hpp"

#include <cstdlib>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

TEST_CASE("CLI fails when the G-code cannot be written", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "missing-dir" / "print.gcode";

    App::InitParams slice_params = make_params(resolved_profile_sets().front());
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = gcode_path.string();

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE("CLI fails when the slicing result cannot be prepared for export", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);
    const fs::path gcode_path    = temp_dir.path() / "print.gcode";

    // The result is written into a temporary file first. A regular file in place of the temporary
    // folder makes creating it fail for any user. No export job is started then.
    const fs::path temp_file = temp_dir.path() / "not-a-folder";
    {
        boost::nowide::ofstream file(temp_file.string());
        file << "not a folder";
    }
    REQUIRE(fs::is_regular_file(temp_file));
    struct ScopedTempDirOverride
    {
        explicit ScopedTempDirOverride(const fs::path& path)
        {
            Slic3r::set_temp_dir(path);
        }

        ~ScopedTempDirOverride()
        {
            Slic3r::set_temp_dir({});
        }
    } temp_dir_override{temp_file};

    App::InitParams slice_params = make_params(resolved_profile_sets().front());
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = gcode_path.string();

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(gcode_path));
}

TEST_CASE("CLI fails when a model export fails", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);

    App::InitParams export_params = make_params(resolved_profile_sets().front());
    export_params.input.input_files.push_back(cube_stl_path.string());

    fs::path output_path;
    SECTION("STL")
    {
        export_params.action.export_stl = true;
        output_path                     = temp_dir.path() / "missing-dir" / "cube.stl";
    }
    SECTION("OBJ")
    {
        export_params.action.export_obj = true;
        output_path                     = temp_dir.path() / "missing-dir" / "cube.obj";
    }
    SECTION("3MF")
    {
        export_params.action.export_3mf = true;
        output_path                     = temp_dir.path() / "missing-dir" / "cube.3mf";
    }
    export_params.misc.output = output_path.string();

    CHECK(App::CLI::run(export_params) == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(output_path));
}

TEST_CASE("CLI fails when writing the exported model fails", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);

    App::InitParams export_params = make_params(resolved_profile_sets().front());
    export_params.input.input_files.push_back(cube_stl_path.string());

    fs::path output_path;
    SECTION("STL")
    {
        export_params.action.export_stl = true;
        output_path                     = temp_dir.path() / "exported.stl";
    }
    SECTION("OBJ")
    {
        export_params.action.export_obj = true;
        output_path                     = temp_dir.path() / "exported.obj";
    }

    // The output can be opened, but every write into /dev/full fails with ENOSPC.
    boost::system::error_code ec;
    if (!fs::exists("/dev/full", ec)) {
        SKIP("This platform has no /dev/full device.");
    }
    fs::create_symlink("/dev/full", output_path, ec);
    if (ec) {
        SKIP("Cannot create a symbolic link: " << ec.message());
    }
    export_params.misc.output = output_path.string();

    CHECK(App::CLI::run(export_params) == EXIT_FAILURE);
}

TEST_CASE("CLI fails to export SLA slices for an FFF printer", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path cube_stl_path = write_cube_stl(temp_dir.path(), "cube.stl", 20.);

    App::InitParams slice_params = make_params(resolved_profile_sets().front());
    slice_params.input.input_files.push_back(cube_stl_path.string());
    slice_params.action.export_sla = true;
    slice_params.misc.output       = temp_dir.path().string();

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK(find_sla_archives(temp_dir.path()).empty());
}

TEST_CASE("CLI fails to show model info without an input file", "[cli]")
{
    App::InitParams info_params   = make_params(resolved_profile_sets().front());
    info_params.action.model_info = true;

    CHECK(App::CLI::run(info_params) == EXIT_FAILURE);
}

TEST_CASE("CLI fails to slice without a loaded input file", "[cli]")
{
    const ScopedTempDir temp_dir;

    App::InitParams slice_params     = make_params(resolved_profile_sets().front());
    slice_params.action.export_gcode = true;
    slice_params.misc.output         = temp_dir.path().string();

    SECTION("no input file") {}
    SECTION("an input file that cannot be loaded")
    {
        const fs::path invalid_stl_path = temp_dir.path() / "invalid.stl";
        {
            boost::nowide::ofstream invalid_stl(invalid_stl_path.string());
            invalid_stl << "not an STL file";
        }
        slice_params.input.input_files.push_back(invalid_stl_path.string());
    }

    CHECK(App::CLI::run(slice_params) == EXIT_FAILURE);
    CHECK(count_gcode_files(temp_dir.path()) == 0);
}

TEST_CASE("CLI fails when the preset cache cannot be written", "[cli]")
{
    // A directory in place of the cache file makes opening the cache file fail.
    const fs::path cache_path = fs::path(Slic3r::data_dir()) / "cache" / "bundle_cache";
    REQUIRE_FALSE(fs::exists(cache_path));
    fs::create_directories(cache_path);

    struct RemoveCachePath
    {
        const fs::path& path;

        ~RemoveCachePath()
        {
            boost::system::error_code ec;
            fs::remove_all(path, ec);
        }
    } remove_cache_path{cache_path};

    App::InitParams cache_params;
    cache_params.action.generate_preset_cache = true;

    CHECK(App::CLI::run(cache_params) == EXIT_FAILURE);
    CHECK(fs::is_directory(cache_path));
}

TEST_CASE("CLI fails when the footprint of the preset cache cannot be calculated", "[cli]")
{
    // A symbolic link pointing to itself in an otherwise unused folder of the user presets does not
    // prevent loading the presets, but hashing the folder for the cache footprint fails for any
    // user, including a privileged one.
    const fs::path unused_dir = fs::path(Slic3r::data_dir()) / "presets" / "user" / "unused";
    REQUIRE_FALSE(fs::exists(unused_dir));
    fs::create_directories(unused_dir);

    struct RemoveUnusedDir
    {
        const fs::path& path;

        ~RemoveUnusedDir()
        {
            boost::system::error_code ec;
            fs::remove_all(path, ec);
        }
    } remove_unused_dir{unused_dir};

    boost::system::error_code ec;
    fs::create_symlink("loop", unused_dir / "loop", ec);
    if (ec) {
        SKIP("Cannot create a symbolic link: " << ec.message());
    }

    const fs::path cache_path = fs::path(Slic3r::data_dir()) / "cache" / "bundle_cache";
    REQUIRE_FALSE(fs::exists(cache_path));

    App::InitParams cache_params;
    cache_params.action.generate_preset_cache = true;

    CHECK(App::CLI::run(cache_params) == EXIT_FAILURE);
    // No cache without the footprint is left behind.
    CHECK_FALSE(fs::exists(cache_path));
    fs::remove(cache_path, ec);
}

TEST_CASE("CLI fails when the configuration schema cannot be written", "[cli]")
{
    const ScopedTempDir temp_dir;

    fs::path schema_path;
    SECTION("the file cannot be created")
    {
        schema_path = temp_dir.path() / "missing-dir" / "schema.json";
    }
    SECTION("writing into the created file fails")
    {
        // The output can be opened, but every write into /dev/full fails with ENOSPC.
        boost::system::error_code ec;
        if (!fs::exists("/dev/full", ec)) {
            SKIP("This platform has no /dev/full device.");
        }
        schema_path = "/dev/full";
    }

    App::InitParams schema_params;
    schema_params.action.dump_json_model      = true;
    schema_params.misc.config_model_json_file = schema_path.string();

    CHECK(App::CLI::run(schema_params) == EXIT_FAILURE);
}

TEST_CASE("CLI saves the configuration", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path config_path = temp_dir.path() / "config.json";

    App::InitParams save_params           = make_params(resolved_profile_sets().front());
    save_params.action.configuration_save = true;
    save_params.misc.output               = config_path.string();

    CHECK(App::CLI::run(save_params) == EXIT_SUCCESS);
    REQUIRE(fs::is_regular_file(config_path));
    CHECK(fs::file_size(config_path) > 0);
}

TEST_CASE("CLI loads a configuration file only with hardware that can be used", "[cli]")
{
    using Biz::Format::ProjectFileConstants::PRESET_METADATA;
    const ScopedTempDir temp_dir;
    const fs::path config_path = temp_dir.path() / "config.json";
    {
        App::InitParams save_params           = make_params(resolved_profile_sets().front());
        save_params.action.configuration_save = true;
        save_params.misc.output               = config_path.string();
        REQUIRE(App::CLI::run(save_params) == EXIT_SUCCESS);
    }
    const auto read_json = [](const fs::path& path)
    {
        boost::nowide::ifstream file(path.string());
        return nlohmann::ordered_json::parse(file);
    };
    const nlohmann::ordered_json config = read_json(config_path);

    // --load of the file, and --save of the loaded configuration.
    const fs::path resaved_path = temp_dir.path() / "resaved.json";
    App::InitParams load_params;
    load_params.action.configuration_save = true;
    load_params.misc.output               = resaved_path.string();

    SECTION("the saved file")
    {
        load_params.input.config_files = {config_path.string()};
        CHECK(App::CLI::run(load_params) == EXIT_SUCCESS);
        REQUIRE(fs::is_regular_file(resaved_path));
        // The same hardware, the id of the printer configuration is generated by each run.
        nlohmann::ordered_json resaved_hw_config =
            read_json(resaved_path).at(PRESET_METADATA).at("hw_config");
        nlohmann::ordered_json hw_config = config.at(PRESET_METADATA).at("hw_config");
        resaved_hw_config.erase("config_id");
        hw_config.erase("config_id");
        CHECK(resaved_hw_config == hw_config);
    }
    SECTION("a tool count which does not match the tools")
    {
        nlohmann::ordered_json invalid = config;
        nlohmann::ordered_json& hw_config{invalid.at(PRESET_METADATA).at("hw_config")};
        hw_config["tool_count"]     = hw_config.at("tool_count").get<int>() + 1;
        const fs::path invalid_path = temp_dir.path() / "invalid.json";
        {
            boost::nowide::ofstream file(invalid_path.string());
            file << invalid.dump(2);
        }
        load_params.input.config_files = {invalid_path.string()};
        CHECK(App::CLI::run(load_params) == EXIT_FAILURE);
        CHECK_FALSE(fs::exists(resaved_path));
    }
}

TEST_CASE("CLI fails when the configuration cannot be saved", "[cli]")
{
    const ScopedTempDir temp_dir;

    fs::path config_path;
    SECTION("the file cannot be created")
    {
        config_path = temp_dir.path() / "missing-dir" / "config.json";
    }
    SECTION("writing into the created file fails")
    {
        // The output can be opened, but every write into /dev/full fails with ENOSPC.
        boost::system::error_code ec;
        if (!fs::exists("/dev/full", ec)) {
            SKIP("This platform has no /dev/full device.");
        }
        config_path = "/dev/full";
    }

    App::InitParams save_params           = make_params(resolved_profile_sets().front());
    save_params.action.configuration_save = true;
    save_params.misc.output               = config_path.string();

    CHECK(App::CLI::run(save_params) == EXIT_FAILURE);
}

TEST_CASE("CLI fails to query the profiles of an unknown printer", "[cli]")
{
    App::InitParams query_params;
    query_params.action.query_print_tool_filament_profiles = true;
    query_params.input.printer_profile_presets.push_back("No Such Printer");

    CHECK(App::CLI::run(query_params) == EXIT_FAILURE);
}

TEST_CASE("CLI fails when the queried printer models cannot be written", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_path = temp_dir.path() / "missing-dir" / "printers.json";

    App::InitParams query_params;
    query_params.action.query_printer_models = true;
    query_params.misc.output                 = output_path.string();

    CHECK(App::CLI::run(query_params) == EXIT_FAILURE);
    CHECK_FALSE(fs::exists(output_path));
}
