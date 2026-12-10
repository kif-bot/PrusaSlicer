#include "Slic3r/Biz/Config/ConfigFile.hpp"

#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Biz/Config/SelectedPresetJson.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"

#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <exception>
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

    nlohmann::ordered_json json;
    json[PRESET_METADATA] = nlohmann::ordered_json(preset_metadata);
    sort_features(json[PRESET_METADATA]);
    json[CONFIGURATION] =
        std::visit([](const auto& config) { return to_json(config); }, config_pack);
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

} // namespace Slic3r::Biz::Config
