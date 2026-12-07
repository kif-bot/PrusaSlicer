#include "Slic3r/App/CLI/ProfilePresetSelection.hpp"

#include "Slic3r/App/Init.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/ResultExport/BedExport.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/LegacyFormat.hpp"
#include "Slic3r/Log.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <ranges>
#include <tl/expected.hpp>
#include <utility>
#include <variant>

#include <boost/algorithm/string/join.hpp>

using Slic3r::Biz::Preset::PresetInteractor;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Preset::EvaluatedMaterialPreset;
using Slic3r::Domain::Preset::EvaluatedPrinterPreset;
using Slic3r::Domain::Preset::EvaluatedPrintPreset;
using Slic3r::Domain::Preset::EvaluatedToolPrintPreset;
using Slic3r::Domain::Preset::HwPrinterConfig;

namespace Slic3r::App {

namespace {

/**
 * @brief Profile names resolved into bundle preset IDs.
 */
struct ResolvedProfilePresets
{
    std::string hw_config_id;
    PrinterTechnology technology{PrinterTechnology::FFF};
    std::string printer_preset_id;
    std::string print_preset_id;
    std::vector<std::string> tool_preset_ids;
    std::vector<std::string> material_preset_ids;
};

tl::expected<ResolvedProfilePresets, std::string> resolve_profile_presets(
    PresetInteractor& preset_interactor,
    const ProfilePresetSelectionRequest& request
)
{
    using HwConfigViewItem = std::pair<std::reference_wrapper<const HwPrinterConfig>, bool>;
    using PrinterPresetViewItem =
        std::pair<std::reference_wrapper<const EvaluatedPrinterPreset::Preset>, bool>;
    using PrintPresetViewItem =
        std::pair<std::reference_wrapper<const EvaluatedPrintPreset::Preset>, bool>;
    using ToolPresetViewItem =
        std::pair<std::reference_wrapper<const EvaluatedToolPrintPreset::Preset>, bool>;
    using MaterialPresetViewItem =
        std::pair<std::reference_wrapper<const EvaluatedMaterialPreset::Preset>, bool>;

    std::string errors;

    if (request.print_profile_name.empty()
        || request.material_profile_names.empty()
        || request.printer_profile_name.empty())
    {
        errors +=
            "\nRequest is not completed. All of Print/Material/Printer profiles have to be entered";
        return tl::make_unexpected(errors);
    }

    // The printer profile is matched by the HwPrinterConfig name.
    const HwPrinterConfig* found_hw_config = nullptr;
    for (const HwConfigViewItem hw_config_item : preset_interactor.get_printer_configs()) {
        if (hw_config_item.first.get().name == request.printer_profile_name) {
            found_hw_config = &hw_config_item.first.get();
            break;
        }
    }

    if (found_hw_config == nullptr) {
        errors += "\n"
            + Slic3r::format("Printer profile '%1%' wasn't found.", request.printer_profile_name);
        return tl::make_unexpected(errors);
    }

    ResolvedProfilePresets resolved_presets;
    resolved_presets.hw_config_id = found_hw_config->id;
    resolved_presets.technology   = found_hw_config->technology;

    // The printer preset that belongs to the HwPrinterConfig.
    for (const PrinterPresetViewItem printer_preset_item :
         preset_interactor.get_printer_presets(resolved_presets.hw_config_id))
    {
        resolved_presets.printer_preset_id = printer_preset_item.first.get().id;
        break;
    }

    if (resolved_presets.printer_preset_id.empty()) {
        errors += "\n"
            + Slic3r::format("Printer profile '%1%' wasn't found.", request.printer_profile_name);
    }

    // The print profile is matched by the preset name.
    if (!resolved_presets.printer_preset_id.empty()) {
        for (const PrintPresetViewItem print_preset_item : preset_interactor.get_print_presets(
                 resolved_presets.hw_config_id,
                 resolved_presets.printer_preset_id
             ))
        {
            if (print_preset_item.first.get().name == request.print_profile_name) {
                resolved_presets.print_preset_id = print_preset_item.first.get().id;
                break;
            }
        }

        if (resolved_presets.print_preset_id.empty()) {
            errors += "\n"
                + Slic3r::format("Print profile '%1%' wasn't found.", request.print_profile_name);
        }
    }

    if (!errors.empty()) {
        return tl::make_unexpected(errors);
    }

    // Adjust the material preset list and the tool print preset list based on printer technology.
    std::vector<std::string> material_profile_names = request.material_profile_names;
    std::vector<std::string> tool_profile_names     = request.tool_profile_names;
    if (resolved_presets.technology == PrinterTechnology::SLA) {
        if (material_profile_names.size() > 1) {
            SPDLOG_WARN(
                "Note: More than one SLA material profiles were entered. Extras material profiles will be ignored."
            );
            material_profile_names.resize(1);
        }

        // SLA printers have no tool print presets.
        tool_profile_names.clear();
    } else {
        const size_t extruders_count = found_hw_config->tool_count;

        // For FDM, adjust the material count to match the extruder count.
        if (!material_profile_names.empty()) {
            if (extruders_count > material_profile_names.size()) {
                SPDLOG_WARN(
                    "Note: Less than needed filament profiles were entered. Missed filament profiles will be filled with first material."
                );
                material_profile_names.resize(extruders_count, material_profile_names.front());
            } else if (extruders_count < material_profile_names.size()) {
                SPDLOG_WARN(
                    "Note: More than needed filament profiles were entered. Extra filament profiles will be ignored."
                );
                material_profile_names.resize(extruders_count);
            }
        }

        // For FDM, adjust the tool print count to match the extruder count.
        if (!tool_profile_names.empty()) {
            if (extruders_count > tool_profile_names.size()) {
                SPDLOG_WARN(
                    "Note: Less than needed tool print profiles were entered. Missed tool print profiles will be filled with first tool print."
                );
                tool_profile_names.resize(extruders_count, tool_profile_names.front());
            } else if (extruders_count < tool_profile_names.size()) {
                SPDLOG_WARN(
                    "Note: More than needed tool print profiles were entered. Extra tool print profiles will be ignored."
                );
                tool_profile_names.resize(extruders_count);
            }
        }
    }

    for (size_t tool_idx = 0; tool_idx < tool_profile_names.size(); ++tool_idx) {
        const std::string& tool_profile_name = tool_profile_names[tool_idx];
        std::string found_tool_preset_id;
        for (const ToolPresetViewItem tool_preset_item : preset_interactor.get_tool_print_presets(
                 resolved_presets.hw_config_id,
                 resolved_presets.printer_preset_id,
                 resolved_presets.print_preset_id,
                 tool_idx
             ))
        {
            if (tool_preset_item.first.get().name == tool_profile_name) {
                found_tool_preset_id = tool_preset_item.first.get().id;
                break;
            }
        }

        if (found_tool_preset_id.empty()) {
            errors +=
                "\n" + Slic3r::format("Tool print profile '%1%' wasn't found.", tool_profile_name);
        } else {
            resolved_presets.tool_preset_ids.push_back(found_tool_preset_id);
        }
    }

    for (size_t material_idx = 0; material_idx < material_profile_names.size(); ++material_idx) {
        const std::string& material_profile_name = material_profile_names[material_idx];
        std::string found_material_preset_id;
        for (const MaterialPresetViewItem material_preset_item :
             preset_interactor.get_material_presets(
                 resolved_presets.hw_config_id,
                 resolved_presets.printer_preset_id,
                 resolved_presets.print_preset_id,
                 material_idx
             ))
        {
            if (material_preset_item.first.get().name == material_profile_name) {
                found_material_preset_id = material_preset_item.first.get().id;
                break;
            }
        }

        if (found_material_preset_id.empty()) {
            errors += "\n"
                + Slic3r::format("Material profile '%1%' wasn't found.", material_profile_name);
        } else {
            resolved_presets.material_preset_ids.push_back(found_material_preset_id);
        }
    }

    if (!errors.empty()) {
        return tl::make_unexpected(errors);
    }

    return resolved_presets;
}

} // namespace

std::optional<std::string> select_profile_presets_by_name(
    PresetInteractor& preset_interactor,
    const ProfilePresetSelectionRequest& request
)
{
    const tl::expected<ResolvedProfilePresets, std::string> resolved_presets =
        resolve_profile_presets(preset_interactor, request);
    if (!resolved_presets.has_value()) {
        return resolved_presets.error();
    }

    preset_interactor.select_printer_preset(
        resolved_presets->hw_config_id,
        resolved_presets->printer_preset_id
    );
    preset_interactor.select_print_preset(resolved_presets->print_preset_id);

    for (size_t tool_idx = 0; tool_idx < resolved_presets->tool_preset_ids.size(); ++tool_idx) {
        preset_interactor.select_tool_print_preset(
            tool_idx,
            resolved_presets->tool_preset_ids[tool_idx]
        );
    }

    for (size_t material_idx = 0; material_idx < resolved_presets->material_preset_ids.size();
         ++material_idx)
    {
        preset_interactor.select_material_preset(
            material_idx,
            resolved_presets->material_preset_ids[material_idx]
        );
    }

    return std::nullopt;
}

namespace {

/**
 * @brief Returns @p text without the spaces at its ends.
 */
std::string trim_spaces(const std::string_view text)
{
    const std::size_t begin = text.find_first_not_of(' ');
    if (begin == std::string_view::npos) {
        return {};
    }
    return std::string{text.substr(begin, text.find_last_not_of(' ') + 1 - begin)};
}

/**
 * @brief The values given for one printer, see assign_profile_presets().
 */
struct AssignedValues
{
    PrinterProfilePresets presets;
    bool has_printer_profile{false};
    bool has_print_profile{false};
    /** Whether the earlier values of the list options named the printer, if there were any. */
    std::optional<bool> material_value_named_printer;
    std::optional<bool> tool_value_named_printer;
};

} // namespace

tl::expected<PrinterProfileValue, std::string>
read_printer_prefix(const Domain::Project& project, const std::string_view value)
{
    return read_printer_prefix(Biz::ResultExport::printer_preset_names(project), value);
}

tl::expected<PrinterProfileValue, std::string>
read_printer_prefix(const std::vector<std::string>& preset_names, const std::string_view value)
{
    const std::size_t separator = value.find(':');
    if (separator == 0) {
        // A leading colon gives no printer, the value is the text after it.
        return PrinterProfileValue{
            .printer_index = std::nullopt,
            .profile       = std::string{value.substr(1)}
        };
    }

    const std::string name = separator == std::string_view::npos ?
        std::string{} :
        trim_spaces(value.substr(0, separator));
    if (name.empty() || !Biz::ResultExport::names_printer(preset_names, name)) {
        return PrinterProfileValue{.printer_index = std::nullopt, .profile = std::string{value}};
    }

    const std::variant<std::size_t, std::string> found =
        Biz::ResultExport::find_printer(preset_names, name);
    if (const std::string* error = std::get_if<std::string>(&found)) {
        return tl::make_unexpected(*error);
    }
    return PrinterProfileValue{
        .printer_index = std::get<std::size_t>(found),
        .profile       = std::string{value.substr(separator + 1)}
    };
}

std::vector<std::string> unoccupied_printer_warnings(
    const std::string_view option,
    const std::vector<GivenPrinterValue>& values,
    const std::vector<std::string>& names,
    const std::vector<std::size_t>& printers_holding_objects
)
{
    std::vector<std::string> result;
    if (printers_holding_objects.size() != 1) {
        return result;
    }
    const std::size_t occupied_printer = printers_holding_objects.front();
    if (std::ranges::any_of(
            values,
            [occupied_printer](const GivenPrinterValue& given)
            { return given.printer_index == occupied_printer; }
        ))
    {
        return result;
    }
    for (const GivenPrinterValue& given : values) {
        if (!given.named_printer || !given.printer_index.has_value()) {
            continue;
        }
        result.push_back(
            std::string{option}
            + " \""
            + given.value
            + "\": The value is for the printer "
            + names.at(given.printer_index.value())
            + ", which holds no objects, and the printer "
            + names.at(occupied_printer)
            + " holding the objects gets no value of "
            + std::string{option}
            + ". If the text before the first colon is not meant as a printer name, start the "
              "value with a colon: the text after that colon is the value as it is."
        );
    }
    return result;
}

std::vector<std::string> split_profile_list(const std::string& value)
{
    if (value.find(',') == std::string::npos) {
        return {value};
    }

    std::vector<std::string> result;
    std::size_t begin = 0;
    while (begin <= value.size()) {
        std::size_t end = value.find(',', begin);
        if (end == std::string::npos) {
            end = value.size();
        }
        if (end > begin) {
            result.push_back(value.substr(begin, end - begin));
        }
        begin = end + 1;
    }
    return result;
}

std::vector<std::size_t> printers_holding_objects(const Domain::Project& project)
{
    std::vector<std::size_t> result;
    for (std::size_t index = 0; index < project.config_containers().size(); ++index) {
        if (!Biz::ResultExport::occupied_beds(*project.config_containers()[index]).empty()) {
            result.push_back(index);
        }
    }
    return result;
}

tl::expected<std::vector<PrinterProfilePresets>, std::string> assign_profile_presets(
    const InputParams& input,
    const Domain::Project* const project,
    const std::vector<std::string>& printer_preset_names,
    const std::size_t selected_printer,
    std::vector<std::string>* const warnings
)
{
    std::vector<std::string> preset_names;
    std::vector<std::string> names;
    std::vector<std::size_t> occupied_printers;
    if (project != nullptr) {
        preset_names      = printer_preset_names;
        names             = Biz::ResultExport::printer_names(preset_names);
        occupied_printers = printers_holding_objects(*project);
    }
    const bool several_printers = occupied_printers.size() > 1;
    std::vector<std::string> occupied_names;
    for (const std::size_t index : occupied_printers) {
        occupied_names.push_back(names[index]);
    }

    // The printer of the values without a printer name: the only printer holding objects, or the
    // selected printer when no printer does. Nothing for an input without printers.
    std::optional<std::size_t> unnamed_printer;
    if (occupied_printers.size() == 1) {
        unnamed_printer = occupied_printers.front();
    } else if (occupied_printers.empty() && selected_printer < names.size()) {
        unnamed_printer = selected_printer;
    }

    // The values of every printer given some, keyed by the index of the printer.
    std::map<std::optional<std::size_t>, AssignedValues> printers;
    const auto printer_values =
        [&printers, &names](const std::optional<std::size_t> index) -> AssignedValues&
    {
        AssignedValues& values       = printers[index];
        values.presets.printer_index = index;
        if (index.has_value()) {
            values.presets.printer_name = names[index.value()];
        }
        return values;
    };

    // Returns the values of the printer @p value of @p option is given for, and the value
    // without the printer name.
    const auto find_printer_values = [&](const std::string_view option, const std::string& value)
        -> tl::expected<std::pair<AssignedValues*, PrinterProfileValue>, std::string>
    {
        const auto error = [&option, &value](const std::string& message)
        { return tl::make_unexpected(std::string{option} + " \"" + value + "\": " + message); };

        tl::expected<PrinterProfileValue, std::string> read =
            read_printer_prefix(preset_names, value);
        if (!read.has_value()) {
            return error(read.error());
        }
        PrinterProfileValue printer_value = std::move(read.value());

        // A named printer gets the value, also when it holds no objects.
        if (printer_value.printer_index.has_value()) {
            return std::
                pair{&printer_values(printer_value.printer_index), std::move(printer_value)};
        }
        if (several_printers) {
            return error(
                "The project has objects on the beds of several printers ("
                + boost::algorithm::join(occupied_names, ", ")
                + "). Give the printer of every profile as <printer name>:<profile>, e.g. "
                + std::string{option}
                + " \""
                + occupied_names.front()
                + ":"
                + printer_value.profile
                + "\"."
            );
        }
        return std::pair{&printer_values(unnamed_printer), std::move(printer_value)};
    };

    const auto given_more_than_once =
        [](const std::string_view option, const AssignedValues& values)
    {
        return tl::make_unexpected(
            std::string{option}
            + " is given more than once"
            + (values.presets.printer_name.empty() ?
                   "" :
                   " for the printer " + values.presets.printer_name)
            + "."
        );
    };

    // Adds the warnings about the values of @p option naming a printer holding no objects.
    const auto add_warnings =
        [&](const std::string_view option, const std::vector<GivenPrinterValue>& given_values)
    {
        if (warnings == nullptr) {
            return;
        }
        for (std::string& warning :
             unoccupied_printer_warnings(option, given_values, names, occupied_printers))
        {
            warnings->push_back(std::move(warning));
        }
    };

    // Assigns the values of an option taking one profile.
    const auto assign_single =
        [&](const std::string_view option,
            const std::vector<std::string>& option_values,
            bool AssignedValues::* given,
            std::string ProfilePresetSelectionRequest::* profile) -> tl::expected<void, std::string>
    {
        std::vector<GivenPrinterValue> given_values;
        for (const std::string& value : option_values) {
            auto found = find_printer_values(option, value);
            if (!found.has_value()) {
                return tl::make_unexpected(found.error());
            }
            AssignedValues& values = *found->first;
            if (values.*given) {
                return given_more_than_once(option, values);
            }
            given_values.push_back(
                {.value         = value,
                 .printer_index = values.presets.printer_index,
                 .named_printer = found->second.printer_index.has_value()}
            );
            values.*given                   = true;
            values.presets.request.*profile = std::move(found->second.profile);
        }
        add_warnings(option, given_values);
        return {};
    };

    // Assigns the values of an option taking a list of profiles.
    const auto assign_list =
        [&](const std::string_view option,
            const std::vector<std::string>& option_values,
            std::optional<bool> AssignedValues::* value_named_printer,
            std::vector<std::string> ProfilePresetSelectionRequest::* profiles)
        -> tl::expected<void, std::string>
    {
        std::vector<GivenPrinterValue> given_values;
        for (const std::string& value : option_values) {
            auto found = find_printer_values(option, value);
            if (!found.has_value()) {
                return tl::make_unexpected(found.error());
            }
            AssignedValues& values   = *found->first;
            const bool names_printer = found->second.printer_index.has_value();
            if ((values.*value_named_printer).has_value()
                && (names_printer || (values.*value_named_printer).value()))
            {
                return given_more_than_once(option, values);
            }
            std::vector<std::string> split = split_profile_list(found->second.profile);
            // Only a value giving profiles gives the printer a value of the option.
            if (!split.empty()) {
                given_values.push_back(
                    {.value         = value,
                     .printer_index = values.presets.printer_index,
                     .named_printer = names_printer}
                );
            }
            values.*value_named_printer = names_printer;
            for (std::string& profile : split) {
                (values.presets.request.*profiles).push_back(std::move(profile));
            }
        }
        add_warnings(option, given_values);
        return {};
    };

    tl::expected<void, std::string> assigned = assign_single(
        "--printer-profile",
        input.printer_profile_presets,
        &AssignedValues::has_printer_profile,
        &ProfilePresetSelectionRequest::printer_profile_name
    );
    if (assigned.has_value()) {
        assigned = assign_single(
            "--print-profile",
            input.print_profile_presets,
            &AssignedValues::has_print_profile,
            &ProfilePresetSelectionRequest::print_profile_name
        );
    }
    if (assigned.has_value()) {
        assigned = assign_list(
            "--material-profile",
            input.material_profile_presets,
            &AssignedValues::material_value_named_printer,
            &ProfilePresetSelectionRequest::material_profile_names
        );
    }
    if (assigned.has_value()) {
        assigned = assign_list(
            "--tool-print-profile",
            input.tool_profile_presets,
            &AssignedValues::tool_value_named_printer,
            &ProfilePresetSelectionRequest::tool_profile_names
        );
    }
    if (!assigned.has_value()) {
        return tl::make_unexpected(assigned.error());
    }

    if (printers.empty() && !several_printers) {
        // The request is not complete, which selecting the presets reports.
        printer_values(unnamed_printer);
    }

    std::vector<PrinterProfilePresets> result;
    for (AssignedValues& values : printers | std::views::values) {
        result.push_back(std::move(values.presets));
    }
    return result;
}

} // namespace Slic3r::App
