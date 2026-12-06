#pragma once

#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Domain/Preset/SelectedPreset.hpp"

#include <nlohmann/json_fwd.hpp>
#include <string>
#include <tl/expected.hpp>

namespace Slic3r::Biz::Config {

enum ItemParsingIssueType {
    InvalidFormat,
    NotFound,
    ExtraKey,
};

struct ItemParsingIssue {
    ItemParsingIssueType type;
    std::string message;
};

enum GlobalParsingIssue {
    UnableToDeducePrinterTechnology,
    NotAJsonObject,
    InvalidFDMPrinterSettings,
    InvalidFDMToolSettings,
    InvalidFDMPrintSettings,
    InvalidFDMFilamentSettings,
    InvalidFDMProjectSettings,
    InvalidSLAPrinterSettings,
    InvalidSLAMaterialSettings,
    InvalidSLAPrintSettings,
    InvalidSLAProjectSettings,
    FilamentsAndToolsCountIsNotEqual
};


using BoxIssues = std::map<std::string, ItemParsingIssue>;
using LocationIssues = std::variant<BoxIssues, std::vector<BoxIssues>>;
using IssuesPerLocation = std::map<Domain::ConfigLocation, LocationIssues>;

struct LoadResult {
    Domain::ConfigPack config;
    IssuesPerLocation issues;
};

tl::expected<LoadResult, GlobalParsingIssue>
load(const nlohmann::ordered_json&, const Domain::Preset::HwPrinterConfig& hw_config);

BoxIssues load_box(const nlohmann::ordered_json& json, Domain::ConfigBox& box);

/**
 * @brief Preset metadata and configuration of a project which the application can use.
 *
 * Every preset and configuration of a project read from outside the application (a 3MF project,
 * --load, a 2.9 project) reaches Domain::Preset::SelectedPreset::make(), the preset
 * reconciliation, the material selection and the G-code metadata through this type. Only check()
 * creates it, and nothing can change it afterwards, so it always holds data that passed the checks.
 */
class PresetAndConfig
{
public:
    /**
     * @brief Checks that the hardware configuration can be used (get_hw_config_issue() of
     * HwConfigJson) and that the preset metadata and the configuration describe the same printer:
     * the technology, a tool print preset and tool settings per tool, a material and material
     * settings per material slot, and the material database identifiers.
     *
     * @return The checked preset and configuration, or a description of the first issue.
     */
    static tl::expected<PresetAndConfig, std::string>
    check(Domain::Preset::SelectedPresetMetadata preset_metadata, Domain::ConfigPack config_pack);

    /**
     * @brief The selected preset of the checked metadata and configuration.
     */
    Domain::Preset::SelectedPreset make_selected_preset() const;

    const Domain::Preset::SelectedPresetMetadata& preset_metadata() const
    {
        return m_preset_metadata;
    }

    const Domain::ConfigPack& config_pack() const
    {
        return m_config_pack;
    }

private:
    PresetAndConfig(
        Domain::Preset::SelectedPresetMetadata preset_metadata,
        Domain::ConfigPack config_pack
    );

    Domain::Preset::SelectedPresetMetadata m_preset_metadata;
    Domain::ConfigPack m_config_pack;
};

/**
 * @brief Loads the preset metadata and its configuration from a project-config JSON
 * object that has a "preset" and a "configuration" key.
 *
 * @return The checked metadata and configuration, or an error message.
 */
tl::expected<PresetAndConfig, std::string> load_preset_and_config(
    const nlohmann::ordered_json& project_config_json
);

}
