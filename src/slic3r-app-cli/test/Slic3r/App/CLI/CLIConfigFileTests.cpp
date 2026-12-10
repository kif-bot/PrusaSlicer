#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"

#include <cstdlib>
#include <string>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

// The configuration file of PrusaSlicer 3.0: --save writes it, --load reads it.

using namespace Slic3r;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

nlohmann::ordered_json read_json(const fs::path& path)
{
    boost::nowide::ifstream file(path.string());
    return nlohmann::ordered_json::parse(file);
}

void write_json(const fs::path& path, const nlohmann::ordered_json& json)
{
    boost::nowide::ofstream file(path.string());
    file << json.dump();
}

/// --save of the configuration of a printer of the preset bundle into `path`.
void save_configuration(const fs::path& path)
{
    App::InitParams save_params           = make_params(resolved_profile_sets().front());
    save_params.action.configuration_save = true;
    save_params.misc.output               = path.string();
    REQUIRE(App::CLI::run(save_params) == EXIT_SUCCESS);
}

/// --load of `input` and --save of the loaded configuration into `output`.
void load_and_save_configuration(const fs::path& input, const fs::path& output)
{
    App::InitParams params;
    params.input.config_files        = {input.string()};
    params.action.configuration_save = true;
    params.misc.output               = output.string();
    REQUIRE(App::CLI::run(params) == EXIT_SUCCESS);
}

} // namespace

TEST_CASE("--save keeps a print mode of a loaded configuration for --load", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path saved_path = temp_dir.path() / "config.json";
    save_configuration(saved_path);

    // A print mode (vase mode) as a 3MF project stores it: its name, its parameters and the
    // values it overrides.
    const std::string layer_id        = Domain::vase_mode_layer_id();
    nlohmann::ordered_json with_mode  = read_json(saved_path);
    nlohmann::ordered_json& layer     = with_mode["configuration"]["macro_overrides"][layer_id];
    layer["name"]                     = "Vase mode";
    layer["params"]                   = nlohmann::ordered_json::object();
    layer["overrides"]["spiral_vase"] = true;
    layer["slot_overrides"]           = nlohmann::ordered_json::object();
    const fs::path with_mode_path     = temp_dir.path() / "with-mode.json";
    write_json(with_mode_path, with_mode);

    const fs::path resaved_path = temp_dir.path() / "resaved.json";
    load_and_save_configuration(with_mode_path, resaved_path);
    const nlohmann::ordered_json resaved = read_json(resaved_path);

    // The saved layer has the form --load reads back.
    const nlohmann::ordered_json& layers = resaved.at("configuration").at("macro_overrides");
    REQUIRE(layers.contains(layer_id));
    const nlohmann::ordered_json& resaved_layer = layers.at(layer_id);
    REQUIRE(resaved_layer.is_object());
    CHECK(resaved_layer.value("name", std::string{}) == "Vase mode");
    REQUIRE(resaved_layer.contains("overrides"));
    CHECK(resaved_layer.at("overrides") == nlohmann::ordered_json{{"spiral_vase", true}});

    // And --load of the saved file keeps it again.
    const fs::path resaved_again_path = temp_dir.path() / "resaved-again.json";
    load_and_save_configuration(resaved_path, resaved_again_path);
    CHECK(
        read_json(resaved_again_path).at("configuration").at("macro_overrides")
        == resaved.at("configuration").at("macro_overrides")
    );
}
