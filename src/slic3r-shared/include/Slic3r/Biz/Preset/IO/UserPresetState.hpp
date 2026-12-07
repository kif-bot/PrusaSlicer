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
 * newer version is read for the members this version knows, but never written, so that nothing
 * a newer version stored is lost.
 */

namespace Slic3r::Biz::Preset::IO {

/** @brief Name of the file of the printer configurations in BundlePaths::user_config_path. */
inline constexpr const char* USER_PRINTER_CONFIGS_FILE_NAME = "printer_configs.json";
/** @brief Name of the file of the last selection in BundlePaths::user_config_path. */
inline constexpr const char* PRESET_SELECTION_FILE_NAME = "preset_selection.json";

/**
 * @brief An entry of the file of the printer configurations which is not used in this run (it
 * could not be read, or its printer is not available). The entry stays in the file unchanged.
 */
struct NotLoadedPrinterConfig
{
    /** @brief The name of the configuration, if it could be read, otherwise empty. */
    std::string name;
    /** @brief Why the configuration is not used. */
    std::string reason;
};

struct UserPrinterConfigs
{
    /** @brief Configurations read from the file, not checked against the preset bundle yet. */
    std::vector<Domain::Preset::HwPrinterConfig> configs;
    /**
     * @brief The entry of each of the configurations in the file, in the form
     * stored_printer_config_json() returns it.
     */
    std::vector<std::string> configs_json;
    /** @brief Entries which could not be read. */
    std::vector<NotLoadedPrinterConfig> not_loaded;
};

/**
 * @brief Reads the printer configurations of the user from @p path.
 * @return No configurations when the file does not exist; an error message when the file exists
 * but cannot be read or is not a file of printer configurations. Never throws.
 */
tl::expected<UserPrinterConfigs, std::string>
load_user_printer_configs(const boost::filesystem::path& path);

/** @brief Why an existing file must not be written over. */
enum class StoredFileError
{
    /** @brief The file cannot be read, or it is not a file of this kind. */
    Damaged,
    /** @brief The file was written by a newer version, which may store more than this one reads. */
    NewerVersion,
};

/**
 * @brief Checks whether the file @p path may be written over: it does not exist, or it is a file
 * of a version this version writes.
 */
std::optional<StoredFileError> check_stored_file(const boost::filesystem::path& path);

/**
 * @brief Checks whether the file of the last selection @p path may be written over, like
 * check_stored_file(). A file of this version is damaged also when load_preset_selection() cannot
 * read it; a file of a newer version is never damaged for its layout.
 */
std::optional<StoredFileError> check_preset_selection_file(const boost::filesystem::path& path);

/**
 * @brief The entry with the id @p id (as Config::load_hw_config() reads it) of the file of the
 * printer configurations @p path, in the form for comparing of printer_config_json(): the same as
 * UserPrinterConfigs::configs_json read before, or as printer_config_json() of a configuration
 * written with update_user_printer_configs(), when the entry did not change since. Nothing when
 * the file or the entry does not exist.
 * @return The error of check_stored_file() for @p path, or Damaged when it has no list of
 * printer configurations.
 */
tl::expected<std::optional<std::string>, StoredFileError>
stored_printer_config_json(const boost::filesystem::path& path, const std::string& id);

/**
 * @brief Returns the content of the file of the printer configurations at @p path with all of
 * @p configs written into it: a configuration replaces the entry with its id (also an entry of an
 * earlier layout, which Config::load_hw_config() reads), or it is appended.
 * All other entries and members of the file stay as they are.
 * @param replace_damaged When the file is damaged, return a new file instead of the error.
 * @return The error of check_stored_file() for @p path, unless @p replace_damaged.
 */
tl::expected<std::string, StoredFileError> update_user_printer_configs(
    const boost::filesystem::path& path,
    const std::vector<Domain::Preset::HwPrinterConfig>& configs,
    bool replace_damaged
);

/**
 * @brief The JSON of @p config as update_user_printer_configs() writes it, in a form for comparing
 * which does not depend on the order of the members of its objects.
 */
std::string printer_config_json(const Domain::Preset::HwPrinterConfig& config);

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
