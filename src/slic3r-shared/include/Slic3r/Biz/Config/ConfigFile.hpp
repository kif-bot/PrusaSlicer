#pragma once

#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"

#include <boost/filesystem/path.hpp>
#include <nlohmann/json_fwd.hpp>
#include <tl/expected.hpp>

#include <string>

namespace Slic3r::Domain {
class ConfigContainer;
} // namespace Slic3r::Domain

// The configuration file of PrusaSlicer 3.0: written by --save of the command line and by
// File > Export > Export Config of the desktop application, read by --load
// (load_configuration_file()).

namespace Slic3r::Biz::Config {

/**
 * @brief The configuration file of a selected preset and its configuration: a JSON object with
 * - "preset": the selected presets and the printer hardware (SelectedPresetMetadata), and
 * - "configuration": the values, as to_json() of the config pack writes them, and
 * - "virtual_extruders": the virtual extruders of an FDM printer, when it has any,
 * which is how a 3MF project stores a printer, without the beds and the objects. PrusaSlicer 2.x
 * cannot read it.
 */
nlohmann::ordered_json configuration_file_json(
    const Domain::Preset::SelectedPresetMetadata& preset_metadata,
    const Domain::ConfigPack& config_pack
);

/**
 * @brief The configuration file of the selected preset of @p config_container, with the project
 * settings of the container.
 */
nlohmann::ordered_json configuration_file_json(const Domain::ConfigContainer& config_container);

/**
 * @brief The content of the configuration file: configuration_file_json() on one line, followed
 * by a line break.
 */
std::string configuration_file_content(const Domain::ConfigContainer& config_container);

/**
 * @brief Writes the configuration file of @p config_container to @p path. The file is replaced
 * atomically (see Utils::write_file_atomically_with()), so a failed write leaves the previous file.
 *
 * @return Why the file could not be written (a message of the system, not translated).
 */
tl::expected<void, std::string> write_configuration_file(
    const Domain::ConfigContainer& config_container,
    const boost::filesystem::path& path
);

/**
 * @brief Reads a configuration file: the preset and the configuration
 * (load_preset_and_config()), with the virtual extruders the printer can use in the config pack.
 *
 * @return The preset and the configuration, or why they cannot be used.
 */
tl::expected<PresetAndConfig, std::string>
load_configuration_file(const nlohmann::ordered_json& json);

} // namespace Slic3r::Biz::Config
