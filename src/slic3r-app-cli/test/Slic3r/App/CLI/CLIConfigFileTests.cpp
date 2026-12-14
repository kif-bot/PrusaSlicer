#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/CLIApp.hpp"
#include "Slic3r/App/ConfigExport.hpp"
#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Config/ConfigFile.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/Domain/TemplateUtils.hpp"
#include "Slic3r/Domain/VirtualExtruder.hpp"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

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

/// A printer of the preset bundle with several tools, for the virtual extruders.
const TestProfileSet& multi_tool_profile_set()
{
    const std::vector<TestProfileSet>& profile_sets = resolved_profile_sets();
    const auto multi_tool                           = std::find_if(
        profile_sets.begin(),
        profile_sets.end(),
        [](const TestProfileSet& profile_set) { return profile_set.tool_count >= 2; }
    );
    REQUIRE(multi_tool != profile_sets.end());
    return *multi_tool;
}

/// --save of the configuration of a printer of the preset bundle into `path`.
void save_configuration(
    const fs::path& path,
    const TestProfileSet& profile_set = resolved_profile_sets().front()
)
{
    App::InitParams save_params           = make_params(profile_set);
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

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/**
 * @brief The printer of a project which has the preset and the configuration of the configuration
 * file `path`, as the desktop application has it after loading a project with this configuration.
 */
std::unique_ptr<Domain::ConfigContainer> load_config_container(const fs::path& path)
{
    const auto preset_and_config = Biz::Config::load_configuration_file(read_json(path));
    REQUIRE(preset_and_config.has_value());
    auto container                             = std::make_unique<Domain::ConfigContainer>();
    Domain::ConfigContainer& config_container  = *container;
    config_container.mutable_selected_preset() = preset_and_config->make_selected_preset();
    std::visit(
        Domain::overloaded{
            [&config_container](const Domain::ConfigPackFDM& config)
            {
                config_container.project_settings()  = config.project;
                config_container.virtual_extruders() = config.virtual_extruders;
            },
            [&config_container](const Domain::ConfigPackSLA& config)
            { config_container.sla_project_settings() = config.sla_project_settings; }
        },
        preset_and_config->config_pack()
    );
    return container;
}

} // namespace

TEST_CASE("Export Config writes the file --save writes", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path saved_path = temp_dir.path() / "saved.json";
    save_configuration(saved_path);

    // The desktop application exports the same printer.
    const std::unique_ptr<Domain::ConfigContainer> config_container =
        load_config_container(saved_path);
    const fs::path exported_path = temp_dir.path() / "exported.json";
    REQUIRE_FALSE(App::ConfigExport::export_config(*config_container, exported_path).has_value());

    CHECK(read_file(exported_path) == read_file(saved_path));
}

TEST_CASE("--load of an exported configuration gives the same configuration", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path saved_path = temp_dir.path() / "saved.json";
    save_configuration(saved_path);
    const std::unique_ptr<Domain::ConfigContainer> config_container =
        load_config_container(saved_path);
    const fs::path exported_path = temp_dir.path() / "exported.json";
    REQUIRE_FALSE(App::ConfigExport::export_config(*config_container, exported_path).has_value());

    const fs::path resaved_path = temp_dir.path() / "resaved.json";
    load_and_save_configuration(exported_path, resaved_path);

    // The same presets and values; the id of the printer configuration is generated by each run.
    nlohmann::ordered_json exported = read_json(exported_path);
    nlohmann::ordered_json resaved  = read_json(resaved_path);
    exported.at("preset").at("hw_config").erase("config_id");
    resaved.at("preset").at("hw_config").erase("config_id");
    CHECK(resaved == exported);
}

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

TEST_CASE("--save keeps the virtual extruders of a loaded configuration for --load", "[cli]")
{
    const TestProfileSet& profile_set = multi_tool_profile_set();
    const ScopedTempDir temp_dir;
    const fs::path saved_path = temp_dir.path() / "config.json";
    save_configuration(saved_path, profile_set);

    // A blend of the first two tools, as a 3MF project stores it with the printer.
    const int blend_id                = static_cast<int>(profile_set.tool_count) + 1;
    nlohmann::ordered_json with_blend = read_json(saved_path);
    with_blend["virtual_extruders"]   = nlohmann::ordered_json::array(
        {{{"id", blend_id},
            {"kind", "fullspectrum"},
            {"color", "#804020"},
            {"components", {{{"extruder", 1}, {"ratio", 0.25}}, {{"extruder", 2}, {"ratio", 0.75}}}}}}
    );
    const fs::path with_blend_path = temp_dir.path() / "with-blend.json";
    write_json(with_blend_path, with_blend);

    const fs::path resaved_path = temp_dir.path() / "resaved.json";
    load_and_save_configuration(with_blend_path, resaved_path);
    const nlohmann::ordered_json resaved = read_json(resaved_path);
    REQUIRE(resaved.contains("virtual_extruders"));
    // The same entries; the keys of an entry may come in another order.
    CHECK(
        nlohmann::json(resaved.at("virtual_extruders"))
        == nlohmann::json(with_blend.at("virtual_extruders"))
    );
}

TEST_CASE(
    "--load of an exported configuration keeps the virtual extruders and print modes",
    "[cli]"
)
{
    const TestProfileSet& profile_set = multi_tool_profile_set();
    const ScopedTempDir temp_dir;
    const fs::path saved_path = temp_dir.path() / "saved.json";
    save_configuration(saved_path, profile_set);
    const std::unique_ptr<Domain::ConfigContainer> config_container =
        load_config_container(saved_path);
    const std::size_t slot_count =
        config_container->selected_preset().hw_config.material_slot_count();
    REQUIRE(slot_count >= 2);

    // A blend of the first two slots, and a print mode overriding a value of the second slot.
    config_container->virtual_extruders() = {Domain::VirtualExtruder{
        .id         = static_cast<unsigned int>(slot_count) + 1,
        .color      = "#804020",
        .components = {{.extruder_id = 1, .ratio = 0.25}, {.extruder_id = 2, .ratio = 0.75}}
    }};
    Domain::MacroOverridesLayerFDM vase_mode;
    vase_mode.name = "Vase mode";
    vase_mode.overrides.overrides.set("spiral_vase", true);
    vase_mode.slot_overrides.resize(slot_count);
    vase_mode.slot_overrides.at(1).overrides.set("perimeters", 1);
    std::get<Domain::MacroOverridesMapFDM>(
        config_container->mutable_selected_preset().macro_overrides
    )
        .insert_or_assign(Domain::vase_mode_layer_id(), vase_mode);
    const fs::path exported_path = temp_dir.path() / "exported.json";
    REQUIRE_FALSE(App::ConfigExport::export_config(*config_container, exported_path).has_value());

    const fs::path resaved_path = temp_dir.path() / "resaved.json";
    load_and_save_configuration(exported_path, resaved_path);

    const std::unique_ptr<Domain::ConfigContainer> reloaded = load_config_container(resaved_path);
    CHECK(reloaded->virtual_extruders() == config_container->virtual_extruders());
    const Domain::ConfigPack reloaded_config = reloaded->build_print_config();
    const Domain::ConfigPack exported_config = config_container->build_print_config();
    CHECK(
        std::get<Domain::ConfigPackFDM>(reloaded_config).macro_overrides
        == std::get<Domain::ConfigPackFDM>(exported_config).macro_overrides
    );

    nlohmann::ordered_json exported = read_json(exported_path);
    nlohmann::ordered_json resaved  = read_json(resaved_path);
    exported.at("preset").at("hw_config").erase("config_id");
    resaved.at("preset").at("hw_config").erase("config_id");
    CHECK(resaved == exported);
}
