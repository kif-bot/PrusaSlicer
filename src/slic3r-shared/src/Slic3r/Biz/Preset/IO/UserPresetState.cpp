#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"

#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Log.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <iterator>

namespace Slic3r::Biz::Preset::IO {

namespace {

namespace fs = boost::filesystem;
using nlohmann::ordered_json;

/** @brief Version written to both files. */
constexpr std::uint64_t FILE_VERSION = 1;

std::string dump(const ordered_json& json, int indent = -1)
{
    // Does not throw for a string which is not valid UTF-8.
    return json.dump(indent, ' ', false, ordered_json::error_handler_t::replace);
}

/**
 * @brief Reads @p path as a JSON object of a known version.
 * @return Nothing when the file does not exist, an error message when it cannot be used.
 */
tl::expected<std::optional<ordered_json>, std::string> read_versioned_object(const fs::path& path)
{
    boost::system::error_code error;
    const fs::file_status status = fs::status(path, error);
    if (status.type() == fs::file_not_found) {
        return std::nullopt;
    }
    if (error) {
        return tl::unexpected{"The file cannot be accessed: " + error.message()};
    }
    if (status.type() != fs::regular_file) {
        return tl::unexpected{std::string{"The path is not a file."}};
    }

    boost::nowide::ifstream file(path.string(), std::ios::binary);
    if (!file.is_open()) {
        return tl::unexpected{std::string{"The file cannot be opened."}};
    }
    std::string content{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad()) {
        return tl::unexpected{std::string{"The file cannot be read."}};
    }

    ordered_json json = ordered_json::parse(content, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        return tl::unexpected{std::string{"The file is not a JSON object."}};
    }
    const auto version = json.find("version");
    // At the width of a JSON unsigned integer, so that no version reads as another one.
    if (version == json.end()
        || !version->is_number_unsigned()
        || version->get<std::uint64_t>() < 1)
    {
        return tl::unexpected{std::string{"The file has no valid version."}};
    }
    return std::make_optional(std::move(json));
}

/** @brief The string member @p key of @p json, empty when there is none. */
std::string string_member(const ordered_json& json, const char* key)
{
    if (!json.is_object()) {
        return {};
    }
    const auto it = json.find(key);
    return it != json.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

/**
 * @brief The id of the entry @p entry as Config::load_hw_config() reads it: "id" in the layout
 * written until 2025-09, which has no "config_id".
 */
std::string config_id(const ordered_json& entry)
{
    if (entry.is_object() && !entry.contains("config_id")) {
        return string_member(entry, "id");
    }
    return string_member(entry, "config_id");
}

/**
 * @brief @p json in one form for comparing: the members of each object sorted by name, as the
 * order in which a configuration is serialized may differ between two copies of it.
 */
std::string comparable(const ordered_json& json)
{
    return nlohmann::json::parse(dump(json))
        .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string config_name(const ordered_json& entry)
{
    // "name" is the member of the layout written until 2025-09, see Config::load_hw_config().
    std::string name = string_member(entry, "config_name");
    return name.empty() ? string_member(entry, "name") : name;
}

bool is_newer_version(const ordered_json& json)
{
    return json.at("version").get<std::uint64_t>() > FILE_VERSION;
}

tl::expected<StoredPresetRef, std::string> load_ref(const ordered_json& json, const char* key)
{
    if (!json.is_object()) {
        return tl::unexpected{fmt::format("A \"{}\" is not an object.", key)};
    }
    const auto id = json.find("id");
    if (id == json.end() || !id->is_string() || id->get<std::string>().empty()) {
        return tl::unexpected{fmt::format("A \"{}\" has no id.", key)};
    }
    StoredPresetRef ref{.id = id->get<std::string>()};
    if (const auto name = json.find("name"); name != json.end() && name->is_string()) {
        ref.name = name->get<std::string>();
    }
    return ref;
}

tl::expected<std::vector<StoredPresetRef>, std::string>
load_refs(const ordered_json& json, const char* key)
{
    const auto it = json.find(key);
    if (it == json.end() || !it->is_array()) {
        return tl::unexpected{fmt::format("The selection has no \"{}\" list.", key)};
    }
    std::vector<StoredPresetRef> refs;
    for (const ordered_json& entry : *it) {
        tl::expected<StoredPresetRef, std::string> ref = load_ref(entry, key);
        if (!ref) {
            return tl::unexpected{ref.error()};
        }
        refs.push_back(std::move(*ref));
    }
    return refs;
}

ordered_json to_json(const StoredPresetRef& ref)
{
    return ordered_json{{"id", ref.id}, {"name", ref.name}};
}

ordered_json to_json(const std::vector<StoredPresetRef>& refs)
{
    ordered_json json = ordered_json::array();
    for (const StoredPresetRef& ref : refs) {
        json.push_back(to_json(ref));
    }
    return json;
}

} // namespace

tl::expected<UserPrinterConfigs, std::string> load_user_printer_configs(const fs::path& path)
{
    tl::expected<std::optional<ordered_json>, std::string> json = read_versioned_object(path);
    if (!json) {
        return tl::unexpected{json.error()};
    }
    UserPrinterConfigs result;
    if (!json->has_value()) {
        return result;
    }
    const auto entries = (*json)->find("printer_configs");
    if (entries == (*json)->end() || !entries->is_array()) {
        return tl::unexpected{std::string{"The file has no list of printer configurations."}};
    }
    for (const ordered_json& entry : *entries) {
        tl::expected<Domain::Preset::HwPrinterConfig, std::string> config =
            Config::load_hw_config(entry);
        if (config) {
            result.configs.push_back(std::move(*config));
            result.configs_json.push_back(comparable(entry));
        } else {
            result.not_loaded.push_back(
                NotLoadedPrinterConfig{.name = config_name(entry), .reason = config.error()}
            );
        }
    }
    return result;
}

std::optional<StoredFileError> check_stored_file(const fs::path& path)
{
    tl::expected<std::optional<ordered_json>, std::string> json = read_versioned_object(path);
    if (!json) {
        return StoredFileError::Damaged;
    }
    if (json->has_value() && is_newer_version(**json)) {
        return StoredFileError::NewerVersion;
    }
    return std::nullopt;
}

tl::expected<std::optional<std::string>, StoredFileError>
stored_printer_config_json(const fs::path& path, const std::string& id)
{
    tl::expected<std::optional<ordered_json>, std::string> json = read_versioned_object(path);
    if (!json) {
        return tl::unexpected{StoredFileError::Damaged};
    }
    if (!json->has_value()) {
        return std::nullopt;
    }
    if (is_newer_version(**json)) {
        return tl::unexpected{StoredFileError::NewerVersion};
    }
    const auto entries = (*json)->find("printer_configs");
    if (entries == (*json)->end() || !entries->is_array()) {
        return tl::unexpected{StoredFileError::Damaged};
    }
    for (const ordered_json& entry : *entries) {
        if (config_id(entry) == id) {
            return std::make_optional(comparable(entry));
        }
    }
    return std::nullopt;
}

tl::expected<std::string, StoredFileError> update_user_printer_configs(
    const fs::path& path,
    const std::vector<Domain::Preset::HwPrinterConfig>& configs,
    bool replace_damaged
)
{
    const ordered_json
        new_file{{"version", FILE_VERSION}, {"printer_configs", ordered_json::array()}};
    tl::expected<std::optional<ordered_json>, std::string> json = read_versioned_object(path);
    ordered_json root;
    if (!json) {
        if (!replace_damaged) {
            return tl::unexpected{StoredFileError::Damaged};
        }
        root = new_file;
    } else if (!json->has_value()) {
        root = new_file;
    } else {
        root = std::move(**json);
        if (is_newer_version(root)) {
            return tl::unexpected{StoredFileError::NewerVersion};
        }
        if (const auto it = root.find("printer_configs"); it == root.end() || !it->is_array()) {
            if (!replace_damaged) {
                return tl::unexpected{StoredFileError::Damaged};
            }
            root = new_file;
        }
    }

    ordered_json& entries = root["printer_configs"];
    for (const Domain::Preset::HwPrinterConfig& config : configs) {
        const auto same_id = std::ranges::find_if(
            entries,
            [&config](const ordered_json& entry) { return config_id(entry) == config.id; }
        );
        if (same_id != entries.end()) {
            *same_id = ordered_json(config);
        } else {
            entries.push_back(ordered_json(config));
        }
    }
    return dump(root, 4) + "\n";
}

std::string printer_config_json(const Domain::Preset::HwPrinterConfig& config)
{
    return comparable(ordered_json(config));
}

std::string keep_copy_of_damaged_file(const fs::path& path)
{
    const std::time_t now = std::time(nullptr);
    char timestamp[32];
    std::strftime(timestamp, sizeof(timestamp), "%Y%m%d-%H%M%S", std::gmtime(&now));
    const std::string base_name = path.filename().string() + ".damaged-" + timestamp;
    for (int attempt = 1; attempt <= 100; ++attempt) {
        const std::string name =
            attempt == 1 ? base_name : base_name + "-" + std::to_string(attempt);
        const fs::path copy = path.parent_path() / name;
        boost::system::error_code error;
        if (fs::exists(fs::symlink_status(copy, error))) {
            continue;
        }
        // Fails when the copy exists, so nothing is overwritten.
        fs::copy_file(path, copy, error);
        if (error) {
            SPDLOG_ERROR("Unable to keep a copy of {}: {}", path.string(), error.message());
            return {};
        }
        return name;
    }
    return {};
}

namespace {

/** @brief The selection of the versioned object @p root. */
tl::expected<StoredPresetSelection, std::string> parse_preset_selection(const ordered_json& root)
{
    StoredPresetSelection selection;
    for (const auto& [key, ref] :
         {std::pair{"printer_config", &selection.printer_config},
          std::pair{"printer", &selection.printer},
          std::pair{"print", &selection.print}})
    {
        const auto it = root.find(key);
        if (it == root.end()) {
            return tl::unexpected{fmt::format("The selection has no \"{}\".", key)};
        }
        tl::expected<StoredPresetRef, std::string> loaded = load_ref(*it, key);
        if (!loaded) {
            return tl::unexpected{loaded.error()};
        }
        *ref = std::move(*loaded);
    }
    for (const auto& [key, refs] :
         {std::pair{"tool_prints", &selection.tool_prints},
          std::pair{"materials", &selection.materials}})
    {
        tl::expected<std::vector<StoredPresetRef>, std::string> loaded = load_refs(root, key);
        if (!loaded) {
            return tl::unexpected{loaded.error()};
        }
        *refs = std::move(*loaded);
    }
    return selection;
}

} // namespace

tl::expected<std::optional<StoredPresetSelection>, std::string>
load_preset_selection(const fs::path& path)
{
    tl::expected<std::optional<ordered_json>, std::string> json = read_versioned_object(path);
    if (!json) {
        return tl::unexpected{json.error()};
    }
    if (!json->has_value()) {
        return std::nullopt;
    }
    tl::expected<StoredPresetSelection, std::string> selection = parse_preset_selection(**json);
    if (!selection) {
        return tl::unexpected{selection.error()};
    }
    return std::make_optional(std::move(*selection));
}

std::optional<StoredFileError> check_preset_selection_file(const fs::path& path)
{
    tl::expected<std::optional<ordered_json>, std::string> json = read_versioned_object(path);
    if (!json) {
        return StoredFileError::Damaged;
    }
    if (!json->has_value()) {
        return std::nullopt;
    }
    // The layout of a newer version may differ: it is not damaged.
    if (is_newer_version(**json)) {
        return StoredFileError::NewerVersion;
    }
    if (!parse_preset_selection(**json)) {
        return StoredFileError::Damaged;
    }
    return std::nullopt;
}

std::string serialize_preset_selection(const StoredPresetSelection& selection)
{
    const ordered_json json{
        {"version", FILE_VERSION},
        {"printer_config", to_json(selection.printer_config)},
        {"printer", to_json(selection.printer)},
        {"print", to_json(selection.print)},
        {"tool_prints", to_json(selection.tool_prints)},
        {"materials", to_json(selection.materials)},
    };
    return dump(json, 4) + "\n";
}

} // namespace Slic3r::Biz::Preset::IO
