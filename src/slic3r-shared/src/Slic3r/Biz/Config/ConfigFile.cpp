#include "Slic3r/Biz/Config/ConfigFile.hpp"

#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Biz/Config/SelectedPresetJson.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"
#include "Slic3r/Domain/FullConfigSLA.hpp"

#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <exception>
#include <stdexcept>
#include <system_error>
#include <variant>

namespace Slic3r::Biz::Config {

nlohmann::ordered_json configuration_file_json(
    const Domain::Preset::SelectedPresetMetadata& preset_metadata,
    const Domain::ConfigPack& config_pack
)
{
    using Format::ProjectFileConstants::CONFIGURATION;
    using Format::ProjectFileConstants::PRESET_METADATA;

    nlohmann::ordered_json json;
    json[PRESET_METADATA] = nlohmann::ordered_json(preset_metadata);
    json[CONFIGURATION]   = std::visit(
        [](const auto& config) { return nlohmann::ordered_json(Domain::as_boxes(config)); },
        config_pack
    );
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
