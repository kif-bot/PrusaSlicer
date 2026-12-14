#include "Slic3r/App/AppSettingsAdvanced.hpp"

#include "Slic3r/Log.hpp"

#include <nlohmann/json.hpp>

#include <boost/filesystem.hpp>

namespace Slic3r::App {

namespace {

nlohmann::ordered_json pinned_dialogs_to_json(const AppSettingsAdvanced::PinnedDialogs& pinned_dialogs)
{
    nlohmann::ordered_json json_value = nlohmann::ordered_json::object();
    for (const auto& [name, geometry] : pinned_dialogs) {
        json_value[name] = {
            {"left", geometry.left},
            {"top", geometry.top},
            {"width", geometry.width},
            {"height", geometry.height},
            {"maximized", geometry.maximized}
        };
    }
    return json_value;
}

/**
 * @brief Whether the project file @p filepath may still exist. A file which cannot be checked (on a
 * folder which denies access now, say) is kept in the list.
 */
bool may_exist(const std::string& filepath)
{
    // status() reports a missing file as file_not_found (also setting the error), and a file it
    // cannot check as status_error.
    boost::system::error_code error;
    return boost::filesystem::status(filepath, error).type() != boost::filesystem::file_not_found;
}

/**
 * @brief Reads the member @p name of @p json_value into @p value. A missing member leaves @p value
 * unchanged.
 * @return false when the member is there and cannot be read, @p value is unchanged then.
 */
template <typename T>
bool load_member(const nlohmann::ordered_json& json_value, const std::string& name, T& value)
{
    const auto it = json_value.find(name);
    if (it == json_value.end()) {
        return true;
    }
    try {
        T loaded = it->template get<T>();
        value    = std::move(loaded);
        return true;
    } catch (const std::exception& error) {
        SPDLOG_ERROR("Unable to read {}: {}", name, error.what());
        return false;
    }
}

/**
 * @brief Reads the pinned dialogs one by one, so that one which cannot be read does not lose the
 * others.
 * @return false when some dialog could not be read.
 */
bool load_pinned_dialogs(
    const nlohmann::ordered_json& json_value,
    AppSettingsAdvanced::PinnedDialogs& pinned_dialogs
)
{
    const auto it = json_value.find("pinned_dialogs");
    if (it == json_value.end()) {
        return true;
    }
    if (!it->is_object()) {
        SPDLOG_ERROR("Unable to read pinned_dialogs: not an object");
        return false;
    }
    bool all_read = true;
    for (const auto& [name, value] : it->items()) {
        try {
            pinned_dialogs[name] = Yoga::DialogGeometry{
                value.value("left", 0.f),
                value.value("top", 0.f),
                value.value("width", 0.f),
                value.value("height", 0.f),
                value.value("maximized", false)
            };
        } catch (const std::exception& error) {
            SPDLOG_ERROR("Unable to read the position of the dialog {}: {}", name, error.what());
            all_read = false;
        }
    }
    return all_read;
}

/**
 * @brief Forgets the printer configurations stored for a favorite printer preset which a version
 * before the favorites per printer configuration changed since. Such a version keeps that member as
 * it is, but it may remove the printer preset from the favorites, or make it a favorite again in
 * another printer configuration. This version always stores, as the printer configuration the
 * printer preset was made a favorite in, one it is a favorite in, so a mismatch shows the change.
 * The printer preset is then a favorite in all of its printer configurations, as that version
 * showed it.
 *
 * A change which ends with the printer configuration it was made a favorite in being one of those
 * stored is not seen: removed by that version and made a favorite again in one of the stored
 * printer configurations, the printer preset stays a favorite in the stored ones only.
 */
void drop_printer_favorite_configs_of_older_versions(AppSettingsAdvanced& app_settings_advanced)
{
    std::erase_if(
        app_settings_advanced.printer_favorite_configs,
        [&app_settings_advanced](const auto& entry)
        {
            const auto& [id, hw_config_ids] = entry;
            const AppSettingsAdvanced::PrinterFavoriteConfigIds& config_ids =
                app_settings_advanced.printer_favorite_config_ids;
            const auto config_id = config_ids.find(id);
            return !app_settings_advanced.printer_favorite_presets.contains(id)
                || config_id == config_ids.end()
                || !hw_config_ids.contains(config_id->second);
        }
    );
}

} // namespace

void AppSettingsAdvanced::toggle_printer_favorite_preset(
    const std::string& id,
    const std::string& hw_config_id,
    const std::vector<std::string>& preset_hw_config_ids
)
{
    if (hw_config_id.empty()) {
        if (printer_favorite_presets.erase(id) == 0) {
            printer_favorite_presets.insert(id);
        }
        printer_favorite_configs.erase(id);
        printer_favorite_config_ids.erase(id);
        return;
    }
    if (!contains_printer_favorite_preset(id, hw_config_id)) {
        printer_favorite_presets.insert(id);
        printer_favorite_configs[id].insert(hw_config_id);
        printer_favorite_config_ids[id] = hw_config_id;
        return;
    }
    // A favorite in all printer configurations stays one in those listed but this one. The entry
    // moved from here is assigned or erased below.
    const auto configs              = printer_favorite_configs.find(id);
    std::set<std::string> remaining = configs == printer_favorite_configs.end() ?
        std::set<std::string>(preset_hw_config_ids.begin(), preset_hw_config_ids.end()) :
        std::move(configs->second);
    remaining.erase(hw_config_id);
    if (remaining.empty()) {
        printer_favorite_presets.erase(id);
        printer_favorite_configs.erase(id);
        printer_favorite_config_ids.erase(id);
        return;
    }
    // The printer configuration it was made a favorite in last is one it is still a favorite in.
    if (const auto config_id = printer_favorite_config_ids.find(id);
        config_id == printer_favorite_config_ids.end() || !remaining.contains(config_id->second))
    {
        printer_favorite_config_ids[id] = *remaining.begin();
    }
    printer_favorite_configs[id] = std::move(remaining);
}

void AppSettingsAdvanced::
    add_printer_favorite_preset(const std::string& id, const std::string& hw_config_id)
{
    if (!contains_printer_favorite_preset(id, hw_config_id)) {
        toggle_printer_favorite_preset(id, hw_config_id, {});
    }
}

void AppSettingsAdvanced::clear_printer_favorite_presets()
{
    printer_favorite_presets.clear();
    printer_favorite_config_ids.clear();
    printer_favorite_configs.clear();
}

std::string AppSettingsAdvanced::printer_favorite_config_id(const std::string& id) const
{
    const auto it = printer_favorite_config_ids.find(id);
    return it == printer_favorite_config_ids.end() ? std::string{} : it->second;
}

void AppSettingsAdvanced::toggle_material_favorite_preset(const std::string& root_id)
{
    if (material_favorite_presets.contains(root_id)) {
        material_favorite_presets.erase(root_id);
    } else {
        material_favorite_presets.insert(root_id);
    }
}

void AppSettingsAdvanced::use_root_ids_for_material_favorites(
    const std::map<std::string, std::string>& variant_root_ids
)
{
    MaterialFavoritePresets favorites;
    for (const std::string& id : material_favorite_presets) {
        const auto it = variant_root_ids.find(id);
        favorites.insert(it == variant_root_ids.end() ? id : it->second);
    }
    material_favorite_presets = std::move(favorites);
}

void AppSettingsAdvanced::remove_printer_favorite_presets(const std::set<std::string>& ids)
{
    for (const std::string& id : ids) {
        printer_favorite_presets.erase(id);
        printer_favorite_configs.erase(id);
        printer_favorite_config_ids.erase(id);
    }
}

void AppSettingsAdvanced::remove_material_favorite_presets(const std::set<std::string>& ids)
{
    for (const std::string& id : ids) {
        material_favorite_presets.erase(id);
    }
}

void AppSettingsAdvanced::push_recent_project(const std::string& recent_project)
{
    constexpr size_t MaxRecentProjects = 15;

    boost::system::error_code error;
    if (!boost::filesystem::exists(recent_project, error)) {
        return;
    }

    RecentProjects::iterator project_it = std::ranges::find(recent_projects, recent_project);
    if (project_it != recent_projects.end()) {
        recent_projects.erase(project_it);
    }

    recent_projects.insert(recent_projects.cbegin(), recent_project);

    if (recent_projects.size() > MaxRecentProjects) {
        recent_projects.pop_back();
    }

    // validate recent_projects
    std::
        erase_if(recent_projects, [](const std::string& filepath) { return !may_exist(filepath); });
}

bool AppSettingsAdvanced::contains_printer_favorite_preset(
    const std::string& id,
    const std::string& hw_config_id
) const
{
    if (!printer_favorite_presets.contains(id)) {
        return false;
    }
    if (hw_config_id.empty()) {
        return true;
    }
    const auto configs = printer_favorite_configs.find(id);
    return configs == printer_favorite_configs.end() || configs->second.contains(hw_config_id);
}

bool AppSettingsAdvanced::contains_material_favorite_preset(const std::string& root_id) const
{
    return material_favorite_presets.contains(root_id);
}

std::optional<Yoga::DialogGeometry> AppSettingsAdvanced::dialog_geometry(const std::string& name) const
{
    const PinnedDialogs::const_iterator it = pinned_dialogs.find(name);
    if (it == pinned_dialogs.cend()) {
        return std::nullopt;
    }
    return it->second;
}

void AppSettingsAdvanced::set_dialog_geometry(
    const std::string& name,
    const Yoga::DialogGeometry& geometry
)
{
    pinned_dialogs[name] = geometry;
}

void AppSettingsAdvanced::remove_dialog_geometry(const std::string& name)
{
    pinned_dialogs.erase(name);
}

void to_json(
    nlohmann::ordered_json& json_value,
    const Slic3r::App::AppSettingsAdvanced& app_settings_advanced
)
{
    json_value = {
        {"printer_favorite_presets", app_settings_advanced.printer_favorite_presets},
        {"printer_favorite_config_ids", app_settings_advanced.printer_favorite_config_ids},
        {"printer_favorite_configs", app_settings_advanced.printer_favorite_configs},
        {"material_favorite_presets", app_settings_advanced.material_favorite_presets},
        {"recent_projects", app_settings_advanced.recent_projects},
        {"pinned_dialogs", pinned_dialogs_to_json(app_settings_advanced.pinned_dialogs)}
    };
}

std::vector<std::string> load_app_settings_advanced(
    const nlohmann::ordered_json& json_value,
    AppSettingsAdvanced& app_settings_advanced
)
{
    std::vector<std::string> unreadable;
    if (!load_member(
            json_value,
            "printer_favorite_presets",
            app_settings_advanced.printer_favorite_presets
        ))
    {
        unreadable.emplace_back("printer_favorite_presets");
    }
    if (!load_member(
            json_value,
            "printer_favorite_config_ids",
            app_settings_advanced.printer_favorite_config_ids
        ))
    {
        unreadable.emplace_back("printer_favorite_config_ids");
    }
    if (!load_member(
            json_value,
            "printer_favorite_configs",
            app_settings_advanced.printer_favorite_configs
        ))
    {
        unreadable.emplace_back("printer_favorite_configs");
    }
    drop_printer_favorite_configs_of_older_versions(app_settings_advanced);
    if (!load_member(
            json_value,
            "material_favorite_presets",
            app_settings_advanced.material_favorite_presets
        ))
    {
        unreadable.emplace_back("material_favorite_presets");
    }
    if (!load_member(json_value, "recent_projects", app_settings_advanced.recent_projects)) {
        unreadable.emplace_back("recent_projects");
    }
    if (!load_pinned_dialogs(json_value, app_settings_advanced.pinned_dialogs)) {
        unreadable.emplace_back("pinned_dialogs");
    }

    // A project which was deleted or moved since is not offered any more.
    std::erase_if(
        app_settings_advanced.recent_projects,
        [](const std::string& filepath) { return !may_exist(filepath); }
    );
    return unreadable;
}

void from_json(
    const nlohmann::ordered_json& json_value,
    Slic3r::App::AppSettingsAdvanced& app_settings_advanced
)
{
    load_app_settings_advanced(json_value, app_settings_advanced);
}

} // namespace Slic3r::App
