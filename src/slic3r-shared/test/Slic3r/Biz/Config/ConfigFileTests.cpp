#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Config/ConfigFile.hpp"
#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Biz/Config/SelectedPresetJson.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>
#include <variant>
#include <vector>

// The configuration file of PrusaSlicer 3.0, which --save and File > Export > Export Config write.

namespace {

namespace fs = boost::filesystem;
using nlohmann::ordered_json;
using Slic3r::Biz::Config::configuration_file_content;
using Slic3r::Biz::Config::configuration_file_json;
using Slic3r::Biz::Config::write_configuration_file;
using Slic3r::Domain::ConfigContainer;

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

/// A printer whose configuration differs from the defaults in a print and a project value.
std::unique_ptr<ConfigContainer> make_config_container()
{
    using namespace Slic3r::Domain;
    Preset::SelectedPresetMetadata metadata{
        .hw_config = Preset::HwPrinterConfig{
            .technology = PrinterTechnology::FFF,
            .tool_count = 1,
            .tools      = Preset::HwToolConfigs(1)
        }
    };
    metadata.tools.resize(1);
    metadata.materials.resize(1);
    ConfigPackFDM config;
    config.print.items.opt("perimeters").set(5);

    auto config_container                       = std::make_unique<ConfigContainer>();
    config_container->mutable_selected_preset() = Preset::SelectedPreset::make(metadata, config);
    config_container->project_settings()
        .items.opt("extruder_colour")
        .set(std::vector<std::string>{"#FF8000"});
    return config_container;
}

} // namespace

TEST_CASE("The configuration file holds the preset metadata and the configuration", "[ConfigFile]")
{
    const std::unique_ptr<ConfigContainer> container = make_config_container();
    const ConfigContainer& config_container          = *container;
    const ordered_json json                          = configuration_file_json(config_container);

    REQUIRE(json.size() == 2);
    CHECK(json.begin().key() == "preset");
    CHECK(std::next(json.begin()).key() == "configuration");
    CHECK(json.at("preset") == ordered_json(config_container.selected_preset().metadata()));

    // The configuration reads back as the configuration of the container, the project settings
    // included.
    const auto loaded = Slic3r::Biz::Config::
        load(json.at("configuration"), config_container.selected_preset().hw_config);
    REQUIRE(loaded.has_value());
    CHECK(loaded->issues.empty());
    CHECK(loaded->config == config_container.build_print_config());

    CHECK(configuration_file_content(config_container) == json.dump() + "\n");
}

TEST_CASE("The configuration file keeps a print mode", "[ConfigFile]")
{
    using namespace Slic3r::Domain;
    const std::unique_ptr<ConfigContainer> config_container = make_config_container();
    MacroOverridesLayerFDM vase_mode;
    vase_mode.name   = "Vase mode";
    vase_mode.params = {{"count", {"Count", 2}}};
    vase_mode.overrides.overrides.set("spiral_vase", true);
    std::get<MacroOverridesMapFDM>(config_container->mutable_selected_preset().macro_overrides)
        .insert_or_assign(vase_mode_layer_id(), vase_mode);
    const ConfigPack config = config_container->build_print_config();
    REQUIRE(std::get<ConfigPackFDM>(config).macro_overrides.size() == 1);

    // --load reads the configuration with load(), as a project does.
    const ordered_json json = configuration_file_json(*config_container);
    const auto loaded       = Slic3r::Biz::Config::
        load(json.at("configuration"), config_container->selected_preset().hw_config);
    REQUIRE(loaded.has_value());
    CHECK(loaded->issues.empty());
    CHECK(loaded->config == config);
}

TEST_CASE("The configuration file of the same printer is the same file", "[ConfigFile]")
{
    using namespace Slic3r::Domain;
    using Preset::FeatureValue;
    std::vector<std::string> names;
    for (int i = 0; i < 40; ++i) {
        names.push_back("feature_" + std::to_string(i));
    }

    // The features are unordered maps: the same features, inserted in another order or into a
    // map with another history, may be iterated in another order.
    const auto make_metadata = [&names](const bool reversed)
    {
        Preset::SelectedPresetMetadata metadata{
            .hw_config = Preset::HwPrinterConfig{.technology = PrinterTechnology::FFF}
        };
        Preset::FeatureValueMap& features = metadata.hw_config.features;
        if (reversed) {
            features.reserve(1000);
            for (auto name = names.rbegin(); name != names.rend(); ++name) {
                features.emplace(*name, FeatureValue{true});
            }
        } else {
            for (const std::string& name : names) {
                features.emplace(name, FeatureValue{true});
            }
        }
        return metadata;
    };
    const ConfigPack config{ConfigPackFDM{}};
    const ordered_json json = configuration_file_json(make_metadata(false), config);

    CHECK(json.dump() == configuration_file_json(make_metadata(true), config).dump());
    std::vector<std::string> keys;
    for (const auto& [key, value] : json.at("preset").at("hw_config").at("features").items()) {
        keys.push_back(key);
    }
    CHECK(std::is_sorted(keys.begin(), keys.end()));
    CHECK(keys.size() == names.size());
}

TEST_CASE("The configuration file is written, or the reason why not is told", "[ConfigFile]")
{
    const Tests::TestTempDir temp_dir;
    const std::unique_ptr<ConfigContainer> container = make_config_container();
    const ConfigContainer& config_container          = *container;
    const std::string content                        = configuration_file_content(config_container);

    SECTION("a new file")
    {
        const fs::path path = temp_dir.path() / "config.json";
        REQUIRE(write_configuration_file(config_container, path).has_value());
        CHECK(read_file(path) == content);
    }
    SECTION("an existing file is replaced")
    {
        const fs::path path = temp_dir.path() / "config.json";
        write_file(path, "a longer previous content, which must not remain at the end of the file");
        REQUIRE(write_configuration_file(config_container, path).has_value());
        CHECK(read_file(path) == content);
    }
    SECTION("a folder which does not exist")
    {
        const fs::path path = temp_dir.path() / "missing-dir" / "config.json";
        const auto written  = write_configuration_file(config_container, path);
        REQUIRE_FALSE(written.has_value());
        CHECK_FALSE(written.error().empty());
        CHECK_FALSE(fs::exists(path));
    }
    SECTION("a failed write keeps the previous file")
    {
        // A folder in place of the file cannot be replaced.
        const fs::path path = temp_dir.path() / "config.json";
        fs::create_directory(path);
        const auto written = write_configuration_file(config_container, path);
        REQUIRE_FALSE(written.has_value());
        CHECK(fs::is_directory(path));
    }
    SECTION("a device which fails every write")
    {
        boost::system::error_code ec;
        if (!fs::exists("/dev/full", ec)) {
            SKIP("This platform has no /dev/full device.");
        }
        CHECK_FALSE(write_configuration_file(config_container, "/dev/full").has_value());
    }
}
