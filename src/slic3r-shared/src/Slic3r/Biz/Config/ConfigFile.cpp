#include "Slic3r/Biz/Config/ConfigFile.hpp"

#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Biz/Config/SelectedPresetJson.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Biz/Format/VirtualExtruder.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"

#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <exception>
#include <string>
#include <stdexcept>
#include <system_error>
#include <variant>

namespace Slic3r::Biz::Config {

namespace {

/**
 * @brief Orders the keys of every "features" object in @p json, and of the objects within it.
 *
 * The features of the hardware, its tools and the materials are unordered maps, so the same
 * printer would be written with its features in another order by another run, or after another
 * way of loading it. Sorted, the configuration file of the same printer is the same file.
 */
void sort_features(nlohmann::ordered_json& json, const bool in_features = false)
{
    if (json.is_array()) {
        for (nlohmann::ordered_json& element : json) {
            sort_features(element, in_features);
        }
        return;
    }
    if (!json.is_object()) {
        return;
    }
    for (auto& [key, value] : json.items()) {
        sort_features(value, in_features || key == "features");
    }
    if (in_features) {
        // A JSON object keeps its keys sorted.
        json = nlohmann::ordered_json(nlohmann::json(json));
    }
}

} // namespace

nlohmann::ordered_json configuration_file_json(
    const Domain::Preset::SelectedPresetMetadata& preset_metadata,
    const Domain::ConfigPack& config_pack
)
{
    using Format::ProjectFileConstants::CONFIGURATION;
    using Format::ProjectFileConstants::PRESET_METADATA;
    using Format::ProjectFileConstants::VIRTUAL_EXTRUDERS;

    nlohmann::ordered_json json;
    json[PRESET_METADATA] = nlohmann::ordered_json(preset_metadata);
    sort_features(json[PRESET_METADATA]);
    json[CONFIGURATION] =
        std::visit([](const auto& config) { return to_json(config); }, config_pack);
    // As a 3MF project stores them with the printer, see Format::PrusaFile.
    if (const auto* config_fdm = std::get_if<Domain::ConfigPackFDM>(&config_pack);
        config_fdm != nullptr && !config_fdm->virtual_extruders.empty())
    {
        json[VIRTUAL_EXTRUDERS] =
            Format::VirtualExtruder::serialize_virtual_extruders_to_project_json(
                config_fdm->project,
                preset_metadata.hw_config.material_slot_count(),
                config_fdm->virtual_extruders
            );
    }
    return json;
}

nlohmann::ordered_json configuration_file_json(const Domain::ConfigContainer& config_container)
{
    return configuration_file_json(
        config_container.selected_preset().metadata(),
        config_container.build_print_config()
    );
}

std::string configuration_file_content(const Domain::ConfigContainer& config_container)
{
    return configuration_file_json(config_container).dump() + "\n";
}

tl::expected<void, std::string> write_configuration_file(
    const Domain::ConfigContainer& config_container,
    const boost::filesystem::path& path
)
{
    try {
        const std::string content   = configuration_file_content(config_container);
        const std::error_code error = Utils::write_file_atomically_with(
            path,
            [&content](const boost::filesystem::path& file_path)
            {
                boost::nowide::ofstream file(file_path.string(), std::ios::binary);
                if (!file) {
                    throw std::runtime_error("The file could not be created.");
                }
                file << content;
                file.close();
                // Covers a failure to write the content and to flush it on close.
                if (!file) {
                    throw std::runtime_error("The file could not be written.");
                }
            }
        );
        if (error) {
            return tl::make_unexpected(error.message());
        }
    } catch (const std::exception& exception) {
        return tl::make_unexpected(std::string{exception.what()});
    }
    return {};
}

tl::expected<PresetAndConfig, std::string>
load_configuration_file(const nlohmann::ordered_json& json)
{
    using Format::ProjectFileConstants::VIRTUAL_EXTRUDERS;

    tl::expected<PresetAndConfig, std::string> preset_and_config = load_preset_and_config(json);
    const auto virtual_extruders_json = json.find(std::string{VIRTUAL_EXTRUDERS});
    if (!preset_and_config.has_value() || virtual_extruders_json == json.end()) {
        return preset_and_config;
    }
    Domain::ConfigPack config_pack = preset_and_config->config_pack();
    auto* config_fdm               = std::get_if<Domain::ConfigPackFDM>(&config_pack);
    if (config_fdm == nullptr) {
        return preset_and_config;
    }
    // Those the printer can use, as when a 3MF project is loaded (FileLoadingLogic).
    const auto slot_count = static_cast<unsigned int>(
        preset_and_config->preset_metadata().hw_config.material_slot_count()
    );
    const Domain::VirtualExtruders virtual_extruders = Format::VirtualExtruder::
        deserialize_virtual_extruders_from_project_json(*virtual_extruders_json);
    config_fdm->virtual_extruders = Algorithms::VirtualExtruder::compatible_virtual_extruders(
        Algorithms::VirtualExtruder::normalize_virtual_extruders(virtual_extruders),
        slot_count
    );
    return PresetAndConfig::check(preset_and_config->preset_metadata(), std::move(config_pack));
}

} // namespace Slic3r::Biz::Config
