#pragma once

#include "Slic3r/App/Yoga/DialogGeometry.hpp"

#include <nlohmann/json_fwd.hpp>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Slic3r::App {

struct AppSettingsAdvanced : public Yoga::IDialogGeometryStore
{
    /**
     * @brief Ids of the printer presets which are a favorite in some or all of their printer
     * configurations. Versions which do not know the printer configurations of the favorites
     * read this member only, and show such a printer preset as a favorite in all of them.
     */
    using PrinterFavoritePresets = std::set<std::string>;
    /**
     * @brief Id of the printer configuration each favorite printer preset (by its id) was made a
     * favorite in last, one of those it is a favorite in. A separate member, so that versions
     * which do not know it still read the favorites; a favorite which one of them made has none.
     */
    using PrinterFavoriteConfigIds = std::map<std::string, std::string>;
    /**
     * @brief Ids of the printer configurations each favorite printer preset (by its id) is a
     * favorite in. A favorite printer preset without an entry is a favorite in all of its printer
     * configurations: a version before the favorites per printer configuration made it.
     */
    using PrinterFavoriteConfigs  = std::map<std::string, std::set<std::string>>;
    using MaterialFavoritePresets = std::set<std::string>;
    using RecentProjects          = std::vector<std::string>;
    using PinnedDialogs           = std::map<std::string, Yoga::DialogGeometry>;

    /**
     * @brief Makes the printer preset @p id a favorite in the printer configuration
     * @p hw_config_id, or no longer a favorite in it. Its other printer configurations and the
     * other favorites are kept as they are. An empty @p hw_config_id stands for all printer
     * configurations of the printer preset.
     * @param preset_hw_config_ids Ids of all printer configurations of the printer preset @p id.
     * A favorite in all of them which is no longer a favorite in @p hw_config_id stays a favorite
     * in the others listed here.
     */
    void toggle_printer_favorite_preset(
        const std::string& id,
        const std::string& hw_config_id,
        const std::vector<std::string>& preset_hw_config_ids
    );
    /**
     * @brief Makes the printer preset @p id a favorite in the printer configuration
     * @p hw_config_id, when it is not one there already; in all of its printer configurations
     * when @p hw_config_id is empty and it is a favorite in none.
     */
    void add_printer_favorite_preset(const std::string& id, const std::string& hw_config_id);
    /** @brief No printer preset is a favorite any more. */
    void clear_printer_favorite_presets();
    /**
     * @brief Id of the printer configuration the favorite printer preset @p id was made a
     * favorite in, empty when it is not known.
     */
    std::string printer_favorite_config_id(const std::string& id) const;
    void toggle_material_favorite_preset(const std::string& id);
    void push_recent_project(const std::string& recent_project);

    /**
     * @brief Whether the printer preset @p id is a favorite in the printer configuration
     * @p hw_config_id; in some printer configuration when @p hw_config_id is empty.
     */
    bool
    contains_printer_favorite_preset(const std::string& id, const std::string& hw_config_id) const;
    bool contains_material_favorite_preset(const std::string& id) const;

    std::optional<Yoga::DialogGeometry> dialog_geometry(const std::string& name) const override;
    void set_dialog_geometry(const std::string& name, const Yoga::DialogGeometry& geometry) override;
    void remove_dialog_geometry(const std::string& name) override;

    PrinterFavoritePresets printer_favorite_presets;
    PrinterFavoriteConfigIds printer_favorite_config_ids;
    PrinterFavoriteConfigs printer_favorite_configs;
    MaterialFavoritePresets material_favorite_presets;
    RecentProjects recent_projects;
    PinnedDialogs pinned_dialogs;
};

void to_json(
    nlohmann::ordered_json& json_value,
    const Slic3r::App::AppSettingsAdvanced& app_settings_advanced
);
void from_json(
    const nlohmann::ordered_json& json_value,
    Slic3r::App::AppSettingsAdvanced& app_settings_advanced
);

/**
 * @brief Loads the members of @p json_value into @p app_settings_advanced one by one: a member which
 * is missing or cannot be read keeps its value, and the others are still loaded.
 * @return The names of the members which are there and could not be read.
 */
std::vector<std::string> load_app_settings_advanced(
    const nlohmann::ordered_json& json_value,
    AppSettingsAdvanced& app_settings_advanced
);

} // namespace Slic3r::App
