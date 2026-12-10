#include "Slic3r/Biz/Config/ConfigLoad.hpp"
#include <nlohmann/json.hpp>
#include <tl/expected.hpp>
#include "Slic3r/Biz/Config/ConfigJson.hpp" // IWYU pragma: keep
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/Config/SelectedPresetJson.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Domain/RemovedConfigOptions.hpp"
#include "Slic3r/Log.hpp"


namespace Slic3r::Biz::Config {

using Domain::ConfigItem;
using Domain::ConfigLocation;
using Domain::ConfigPackFDM;
using Domain::ConfigPackSLA;
using Domain::EnumValueDef;
using Domain::EnumValueDefs;
using Domain::FDMConfigLocation;
using Domain::FilamentSettings;
using Domain::get_location_name;
using Domain::overloaded;
using Domain::PrinterSettings;
using Domain::PrintSettings;
using Domain::ProjectSettings;
using Domain::SLAConfigLocation;
using Domain::SLAMaterialSettings;
using Domain::SLAPrinterSettings;
using Domain::SLAPrintSettings;
using Domain::SLAProjectSettings;
using Domain::ToolPrintSettings;
using nlohmann::ordered_json;
using Domain::Vec2d;
using Domain::Percentage;
using Domain::FloatOrPercentage;
using Domain::is_std_vector_v;

static BoxIssues
load_box_impl(const ordered_json& json, Domain::ConfigBox& result, bool null_override_is_set);

namespace {

std::optional<std::string> get_enum_issue(const ordered_json& json_value, const EnumValueDefs& enum_def)
{
    if (!json_value.is_string()) {
        return "Value is not string!";
    }
    const auto serialized_value{json_value.get<std::string>()};

    const auto def_it{std::ranges::find_if(enum_def, [&](const EnumValueDef& def) {
        return def.str_serialized == serialized_value;
    })};

    if (def_it == enum_def.end()) {
        return "Value '" + serialized_value + "' is not possible enum value!";
    }
    return std::nullopt;
}

tl::expected<std::string, std::string> parse_enum(
    const ordered_json& json_value,
    const EnumValueDefs& enum_def
)
{
    if (auto issue{get_enum_issue(json_value, enum_def)}) {
        return tl::unexpected{*issue};
    }

    return json_value.get<std::string>();
}

tl::expected<std::vector<std::string>, std::string> parse_enum_vector(
    const ordered_json& json_value,
    const EnumValueDefs& enum_def
)
{
    if (!json_value.is_array()) {
        return tl::unexpected{"Value is not an array!"};
    }
    for (const auto& value : json_value) {
        if (auto issue{get_enum_issue(value, enum_def)}) {
            return tl::unexpected{*issue};
        }
    }

    return json_value.get<std::vector<std::string>>();
}


tl::expected<void, ItemParsingIssue> fill_item(ConfigItem& item, const ordered_json& json_value)
{
    const auto map_error{[&](const std::string& error) {
        return ItemParsingIssue{.type = ItemParsingIssueType::InvalidFormat, .message = error};
    }};

    return item.visit(overloaded(
        [&](Domain::EnumWrapper& enum_wrapper) {
            return parse_enum(json_value, enum_wrapper.def())
                .map([&](const std::string& value) { enum_wrapper.set_string(value); })
                .map_error(map_error);
        },
        [&](Domain::EnumVectorWrapper& enum_vector_wrapper) {
            return parse_enum_vector(json_value, enum_vector_wrapper.def())
                .map([&](const std::vector<std::string>& value) {
                    enum_vector_wrapper.set_strings(value);
                })
                .map_error(map_error);
        },
        [&](auto& box_value) -> tl::expected<void, ItemParsingIssue> {
            using ValueType = std::remove_cvref_t<decltype(box_value)>;
            return parse<ValueType>(json_value)
                .and_then(
                    [&](const ValueType& value) -> tl::expected<void, std::string>
                    {
                        if constexpr (is_std_vector_v<ValueType>) {
                            // The values are repeated for every tool, there has to be one at least.
                            if (item.def().require_tool_parity && value.empty()) {
                                return tl::unexpected{"Value per tool is required!"};
                            }
                        }
                        box_value = value;
                        return {};
                    }
                )
                .map_error(map_error);
        }
    ));
}

std::size_t get_most_common_size(const ordered_json& json)
{
    std::map<std::size_t, std::size_t> sizes_counts;

    for (const auto& [key, value] : json.items()) {
        if (!value.is_array()) {
            continue;
        }
        sizes_counts[value.size()]++;
    }

    if (sizes_counts.empty()) {
        return 0;
    }

    const auto it{std::ranges::max_element(sizes_counts, [](const auto& pair_a, const auto& pair_b) {
        return pair_a.second < pair_b.second;
    })};
    return it->first;
}

template<typename Settings>
struct BoxesLoadResult
{
    std::vector<Settings> settings;
    std::vector<BoxIssues> issues;
};

template<typename Settings>
BoxesLoadResult<Settings> load_boxes(const ordered_json& json)
{
    ASSERT(json.is_object());

    std::set<std::string> json_keys;
    const std::size_t boxes_count{std::max(std::size_t{1}, get_most_common_size(json))};

    std::vector<ordered_json> json_per_box(boxes_count, ordered_json::object());
    for (const auto& [key, value] : json.items()) {
        if (!value.is_array()) {
            continue;
        }
        for (std::size_t i{}; i < value.size(); ++i) {
            if (i >= json_per_box.size()) {
                continue;
            }
            json_per_box.at(i)[key] = value.at(i);
        }
    }

    BoxesLoadResult<Settings> result;
    for (const ordered_json& box_json : json_per_box) {
        Settings settings;
        // In the arrays of a boxes vector, null marks an override that this box does not use.
        const auto issues = load_box_impl(box_json, settings, false);
        result.settings.push_back(settings);
        result.issues.push_back(issues);
    }
    return result;
}

bool is_object(const std::string& location_name, const ordered_json& json)
{
    return json.contains(location_name) && json[location_name].is_object();
}

/**
 * @brief Checks that the preset metadata and the configuration describe the same printer, as
 * Domain::Preset::SelectedPreset::make() and the users of the selected preset require.
 *
 * The hardware configuration itself is checked by get_hw_config_issue() before.
 */
std::optional<std::string> get_consistency_issue(
    const Domain::Preset::SelectedPresetMetadata& metadata,
    const Domain::ConfigPack& config
)
{
    const Domain::Preset::HwPrinterConfig& hw_config{metadata.hw_config};
    if (const auto* config_fdm{std::get_if<ConfigPackFDM>(&config)}) {
        if (hw_config.technology != Domain::PrinterTechnology::FFF) {
            return "The printer technology of the preset and of the configuration differ.";
        }
        if (metadata.tools.size() != hw_config.tools.size()
            || config_fdm->tool.size() != hw_config.tools.size())
        {
            return "The number of tool print presets does not match the tool count.";
        }
        if (metadata.materials.size() != hw_config.material_slot_count()
            || config_fdm->filament.size() != hw_config.material_slot_count())
        {
            return "The number of materials does not match the material slot count.";
        }
    } else {
        if (hw_config.technology != Domain::PrinterTechnology::SLA) {
            return "The printer technology of the preset and of the configuration differ.";
        }
        // The hardware has one material slot (get_hw_config_issue()).
        if (metadata.materials.size() != hw_config.material_slot_count()) {
            return "An SLA preset has to have one material.";
        }
    }
    // SelectedPreset::material_matdb_uuid() reads the identifier of a material slot.
    if (!metadata.material_matdb_uuids.empty()
        && metadata.material_matdb_uuids.size() != metadata.materials.size())
    {
        return "The number of material database identifiers does not match the number of "
               "materials.";
    }
    return std::nullopt;
}

bool is_empty(const std::vector<BoxIssues>& issues)
{
    for (const BoxIssues& box_issues : issues) {
        if (!box_issues.empty()) {
            return false;
        }
    }
    return true;
}
} // namespace

BoxIssues load_box(const ordered_json& json, Domain::ConfigBox& result)
{
    // A single box stores only the overrides it uses, so null is the value of an optional override that is set
    // to "not set", for example a solid infill angle that follows the fill angle.
    return load_box_impl(json, result, true);
}

static BoxIssues
load_box_impl(const ordered_json& json, Domain::ConfigBox& result, const bool null_override_is_set)
{
    ASSERT(json.is_object());

    BoxIssues issues;

    std::set<std::string> json_keys;
    for (const auto& [key, _] : json.items()) {
        json_keys.insert(key);
    }

    for (ConfigItem& item : result.items.all_items()) {
        const auto it{json.find(item.name())};
        if (it != json.end()) {
            fill_item(item, *it).or_else([&](const ItemParsingIssue& issue) {
                issues[item.name()] = issue;
            });
            json_keys.erase(item.name());
        } else {
            issues[item.name()] = {ItemParsingIssueType::NotFound};
        }
    }

    Domain::ConfigOverrides& overrides{result.overrides};
    for (ConfigItem& item : overrides.all_items()) {
        const auto it{json.find(item.name())};
        if (it != json.end()) {
            if (!it->is_null()) {
                fill_item(item, *it) //
                    .map([&]() { overrides.enable(item.name()); })
                    .or_else([&](const ItemParsingIssue& issue) { issues[item.name()] = issue; });
            } else if (null_override_is_set) {
                // Only an optional value accepts null; any other override stays unused, as before.
                (void)fill_item(item, *it).map([&]() { overrides.enable(item.name()); });
            }
            json_keys.erase(item.name());
        }
    }

    for (const std::string& key : json_keys) {
        if (const std::optional<std::string_view> reason{Domain::removed_config_option_reason(key)})
        {
            SPDLOG_INFO("The removed option {} is ignored: {}", key, *reason);
        }
        issues[key] = {ItemParsingIssueType::ExtraKey};
    }

    return issues;
}

tl::expected<LoadResult, GlobalParsingIssue>
load_fdm(const ordered_json& json, const Domain::Preset::HwPrinterConfig& hw_config)
{
    const std::string printer_location_name{get_location_name(FDMConfigLocation::Printer)};
    if (!is_object(printer_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMPrinterSettings};
    }
    PrinterSettings printer_settings;
    const auto printer_issues = load_box(json[printer_location_name], printer_settings);

    const std::string tool_location_name{get_location_name(FDMConfigLocation::Tool)};
    if (!is_object(tool_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMToolSettings};
    }
    auto tool_load_result{load_boxes<ToolPrintSettings>(json[tool_location_name])};
    if (tool_load_result.settings.empty()) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMToolSettings};
    }

    const std::string print_location_name{get_location_name(FDMConfigLocation::Print)};
    if (!is_object(print_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMPrintSettings};
    }
    PrintSettings print_settings;
    const auto print_issues = load_box(json[print_location_name], print_settings);

    const std::string filament_location_name{get_location_name(FDMConfigLocation::Filament)};
    if (!is_object(filament_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMFilamentSettings};
    }
    const auto filament_load_result{load_boxes<FilamentSettings>(json[filament_location_name])};
    if (filament_load_result.settings.empty()) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMFilamentSettings};
    }
    if (filament_load_result.settings.size() != tool_load_result.settings.size()) {
        // In case of empty (no) tool settings, we can just expand those to hw_config.tool_count
        if (tool_load_result.settings.size() == 1
            && tool_load_result.settings.front().items.all_items().empty()
            && tool_load_result.settings.front().overrides.overridden_items().empty())
        {
            tool_load_result.settings.resize(hw_config.tool_count);
        } else {
            return tl::unexpected{GlobalParsingIssue::FilamentsAndToolsCountIsNotEqual};
        }
    }
    // A value per tool of the configuration.
    for (ConfigItem& item : printer_settings.items.all_items()) {
        if (item.def().require_tool_parity) {
            // Not empty, load_box() keeps the default value instead of an empty one.
            const bool fitted =
                Domain::fit_to_tool_count(item, tool_load_result.settings.size());
            ASSERT(fitted);
        }
    }

    const std::string project_location_name{get_location_name(FDMConfigLocation::Project)};
    if (!is_object(project_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidFDMProjectSettings};
    }
    ProjectSettings project_settings;
    const auto project_issues = load_box(json[project_location_name], project_settings);

    // Optional. An object keyed by the layer id, see Config::to_json() for the layer format.
    const std::string macro_overrides_location_name{
        get_location_name(FDMConfigLocation::MacroOverrides)};
    Domain::MacroOverridesMapFDM macro_overrides;
    BoxIssues macro_overrides_issues;
    if (is_object(macro_overrides_location_name, json)) {
        for (const auto& [id, layer_json] : json[macro_overrides_location_name].items()) {
            if (!layer_json.is_object() || !is_object("overrides", layer_json)) {
                macro_overrides_issues[id] = {
                    ItemParsingIssueType::InvalidFormat, "Not a macro overrides layer!"};
                continue;
            }
            Domain::MacroOverridesLayerFDM layer;
            if (const auto name{layer_json.find("name")};
                name != layer_json.end() && name->is_string()) {
                layer.name = name->get<std::string>();
            }
            if (is_object("params", layer_json)) {
                for (const auto& [name, value_json] : layer_json["params"].items()) {
                    if (const auto value{print_mode_param_from_json(value_json)}) {
                        layer.params.insert_or_assign(name, *value);
                    } else {
                        macro_overrides_issues[id + "." + name] = {
                            ItemParsingIssueType::InvalidFormat,
                            "Not a labeled bool, number or string!"};
                    }
                }
            }
            BoxIssues issues{load_box(layer_json["overrides"], layer.overrides)};
            macro_overrides_issues.merge(issues);
            if (is_object("slot_overrides", layer_json) && !layer_json["slot_overrides"].empty()) {
                auto slots_load_result{
                    load_boxes<Domain::MacroSlotOverridesFDM>(layer_json["slot_overrides"])};
                for (std::size_t slot{}; slot < slots_load_result.issues.size(); ++slot) {
                    for (const auto& [key, issue] : slots_load_result.issues.at(slot)) {
                        macro_overrides_issues
                            [id + ".slot_overrides." + std::to_string(slot) + "." + key] = issue;
                    }
                }
                layer.slot_overrides = std::move(slots_load_result.settings);
            }
            macro_overrides.insert_or_assign(id, std::move(layer));
        }
    }

    ConfigPackFDM config;
    config.printer = printer_settings;
    config.tool = tool_load_result.settings;
    config.print = print_settings;
    config.filament = filament_load_result.settings;
    config.project = project_settings;
    config.macro_overrides = std::move(macro_overrides);

    IssuesPerLocation issues;
    if (!printer_issues.empty()) {
        issues.insert({FDMConfigLocation::Printer, printer_issues});
    }
    if (!is_empty(tool_load_result.issues)) {
        issues.insert({FDMConfigLocation::Tool, tool_load_result.issues});
    }
    if (!print_issues.empty()) {
        issues.insert({FDMConfigLocation::Print, print_issues});
    }
    if (!is_empty(filament_load_result.issues)) {
        issues.insert({FDMConfigLocation::Filament, filament_load_result.issues});
    }
    if (!project_issues.empty()) {
        issues.insert({FDMConfigLocation::Project, project_issues});
    }
    if (!macro_overrides_issues.empty()) {
        issues.insert({FDMConfigLocation::MacroOverrides, macro_overrides_issues});
    }

    return LoadResult{.config = std::move(config), .issues = std::move(issues)};
}

tl::expected<LoadResult, GlobalParsingIssue> load_sla(const ordered_json& json)
{
    const std::string printer_location_name{get_location_name(SLAConfigLocation::Printer)};
    if (!is_object(printer_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidSLAPrinterSettings};
    }
    SLAPrinterSettings printer_settings;
    const auto printer_issues = load_box(json[printer_location_name], printer_settings);

    const std::string material_location_name{get_location_name(SLAConfigLocation::Material)};
    if (!is_object(material_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidSLAMaterialSettings};
    }
    SLAMaterialSettings material_settings;
    const auto material_issues = load_box(json[material_location_name], material_settings);

    const std::string print_location_name{get_location_name(SLAConfigLocation::Print)};
    if (!is_object(print_location_name, json)) {
        return tl::unexpected{GlobalParsingIssue::InvalidSLAPrintSettings};
    }
    SLAPrintSettings print_settings;
    const auto print_issues = load_box(json[print_location_name], print_settings);

    // Optional: SLA configurations saved before the SLA project settings existed don't have them.
    const std::string project_location_name{get_location_name(SLAConfigLocation::Project)};
    SLAProjectSettings project_settings;
    BoxIssues project_issues;
    if (json.contains(project_location_name)) {
        if (!is_object(project_location_name, json)) {
            return tl::unexpected{GlobalParsingIssue::InvalidSLAProjectSettings};
        }
        project_issues = load_box(json[project_location_name], project_settings);
    }

    IssuesPerLocation issues;
    if (!printer_issues.empty()) {
        issues.insert({SLAConfigLocation::Printer, printer_issues});
    }
    if (!material_issues.empty()) {
        issues.insert({SLAConfigLocation::Material, material_issues});
    }
    if (!print_issues.empty()) {
        issues.insert({SLAConfigLocation::Print, print_issues});
    }
    if (!project_issues.empty()) {
        issues.insert({SLAConfigLocation::Project, project_issues});
    }

    return LoadResult{
        .config =
            ConfigPackSLA{
                .sla_printer_settings = printer_settings,
                .sla_material_settings = material_settings,
                .sla_print_settings = print_settings,
                .sla_project_settings = project_settings,
            },
        .issues = std::move(issues)
    };
}

std::optional<std::string> parse_technology_at_location(const ordered_json& json, const std::string& location)
{
    if (!is_object(location, json)) {
        return std::nullopt;
    }
    if (!json[location].contains("printer_technology")) {
        return std::nullopt;
    }
    if (!json[location]["printer_technology"].is_string()) {
        return std::nullopt;
    }
    return json[location]["printer_technology"].get<std::string>();
}

std::optional<std::string> parse_technology(const ordered_json& json) {
    const std::string fdm_printer_location_name{get_location_name(FDMConfigLocation::Printer)};
    const std::string sla_printer_location_name{get_location_name(SLAConfigLocation::Printer)};

    if (const auto technology{parse_technology_at_location(json, fdm_printer_location_name)}) {
        if (technology == "FFF") {
            return technology;
        }
    }

    if (const auto technology{parse_technology_at_location(json, sla_printer_location_name)}) {
        if (technology == "SLA") {
            return technology;
        }
    }

    return std::nullopt;
}

tl::expected<LoadResult, GlobalParsingIssue>
load(const ordered_json& json, const Domain::Preset::HwPrinterConfig& hw_config)
{
    if (!json.is_object()) {
        return tl::unexpected{GlobalParsingIssue::NotAJsonObject};
    }

    if (parse_technology(json) == "FFF") {
        return load_fdm(json, hw_config);
    } else if (parse_technology(json) == "SLA") {
        return load_sla(json);
    } else {
        return tl::unexpected{GlobalParsingIssue::UnableToDeducePrinterTechnology};
    }
}

tl::expected<PresetAndConfig, std::string> load_preset_and_config(
    const ordered_json& project_config_json
)
{
    using Format::ProjectFileConstants::CONFIGURATION;
    using Format::ProjectFileConstants::PRESET_METADATA;

    if (!project_config_json.contains(PRESET_METADATA)
        || !project_config_json.contains(CONFIGURATION))
    {
        return tl::make_unexpected(
            std::string{"The configuration is missing the \"preset\" or \"configuration\" data."}
        );
    }

    tl::expected<Domain::Preset::SelectedPresetMetadata, std::string> preset_metadata =
        load_preset_metadata(project_config_json[PRESET_METADATA]);
    if (!preset_metadata.has_value()) {
        return tl::make_unexpected(preset_metadata.error());
    }

    tl::expected<LoadResult, GlobalParsingIssue> config =
        load(project_config_json[CONFIGURATION], preset_metadata.value().hw_config);
    if (!config.has_value()) {
        return tl::make_unexpected(std::string{"The configuration data could not be parsed."});
    }

    return PresetAndConfig::
        check(std::move(preset_metadata.value()), std::move(config.value().config));
}

PresetAndConfig::PresetAndConfig(
    Domain::Preset::SelectedPresetMetadata preset_metadata,
    Domain::ConfigPack config_pack
) :
    m_preset_metadata(std::move(preset_metadata)),
    m_config_pack(std::move(config_pack))
{}

tl::expected<PresetAndConfig, std::string> PresetAndConfig::
    check(Domain::Preset::SelectedPresetMetadata preset_metadata, Domain::ConfigPack config_pack)
{
    if (std::optional<std::string> issue{get_hw_config_issue(preset_metadata.hw_config)}) {
        return tl::make_unexpected(*issue);
    }
    if (std::optional<std::string> issue{get_consistency_issue(preset_metadata, config_pack)}) {
        return tl::make_unexpected(*issue);
    }
    return PresetAndConfig{std::move(preset_metadata), std::move(config_pack)};
}

Domain::Preset::SelectedPreset PresetAndConfig::make_selected_preset() const
{
    return Domain::Preset::SelectedPreset::make(m_preset_metadata, m_config_pack);
}

} // namespace Slic3r::Biz::Config
