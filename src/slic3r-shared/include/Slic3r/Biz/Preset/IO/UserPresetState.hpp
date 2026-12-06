#pragma once

#include "Slic3r/Domain/Preset/HwConfig.hpp"

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

#include <optional>
#include <string>
#include <vector>

/**
 * @file
 * Files of the data folder which keep the printer configurations of the user and the last
 * selected presets between runs of the application. Both are JSON objects with a "version": a
 * newer version is read for the members this version knows, and unknown members are ignored.
 */

namespace Slic3r::Biz::Preset::IO {

/** @brief Name of the file of the printer configurations in BundlePaths::user_config_path. */
inline constexpr const char* USER_PRINTER_CONFIGS_FILE_NAME = "printer_configs.json";
/** @brief Name of the file of the last selection in BundlePaths::user_config_path. */
inline constexpr const char* PRESET_SELECTION_FILE_NAME = "preset_selection.json";

/**
 * @brief An entry of the file of the printer configurations which is not used in this run (it
 * could not be read, or its printer is not available). It is written back unchanged, so that
 * nothing the user configured is lost.
 */
struct KeptPrinterConfig
{
    /** @brief The entry as read, JSON. */
    std::string json;
    /** @brief The name of the configuration, if it could be read, otherwise empty. */
    std::string name;
    /** @brief Why the configuration is not used. */
    std::string reason;
};

struct UserPrinterConfigs
{
    /** @brief Configurations read from the file, not checked against the preset bundle yet. */
    std::vector<Domain::Preset::HwPrinterConfig> configs;
    /** @brief Entries which could not be read. */
    std::vector<KeptPrinterConfig> kept;
};

/**
 * @brief Reads the printer configurations of the user from @p path.
 * @return No configurations when the file does not exist; an error message when the file exists
 * but cannot be read or is not a file of printer configurations. Never throws.
 */
tl::expected<UserPrinterConfigs, std::string>
load_user_printer_configs(const boost::filesystem::path& path);

/**
 * @brief Returns the content of the file of the printer configurations: @p configs followed by
 * the @p kept entries.
 */
std::string serialize_user_printer_configs(
    const std::vector<Domain::Preset::HwPrinterConfig>& configs,
    const std::vector<KeptPrinterConfig>& kept
);

/**
 * @brief Copies @p path to a new file "<file name>.damaged-<UTC time>" in the same folder, so that
 * a file which cannot be read is not lost when it is written again. Never overwrites a file.
 * @return The file name of the copy, empty when no copy could be made.
 */
std::string keep_copy_of_damaged_file(const boost::filesystem::path& path);

/** @brief A stored selected preset: its id, and its name to report it when it is not restored. */
struct StoredPresetRef
{
    std::string id;
    std::string name;

    bool operator==(const StoredPresetRef&) const = default;
};

/**
 * @brief The last selected presets. Only ids are stored, so unsaved changes of the presets are
 * not restored.
 */
struct StoredPresetSelection
{
    StoredPresetRef printer_config;
    StoredPresetRef printer;
    StoredPresetRef print;
    std::vector<StoredPresetRef> tool_prints;
    std::vector<StoredPresetRef> materials;

    bool operator==(const StoredPresetSelection&) const = default;
};

/**
 * @brief Reads the last selection from @p path.
 * @return Nothing when the file does not exist; an error message when the file exists but cannot
 * be read or holds no selection. Never throws.
 */
tl::expected<std::optional<StoredPresetSelection>, std::string>
load_preset_selection(const boost::filesystem::path& path);

/** @brief Returns the content of the file of the last selection. */
std::string serialize_preset_selection(const StoredPresetSelection& selection);

} // namespace Slic3r::Biz::Preset::IO
