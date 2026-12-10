#include "libslic3r/ConfigValidation.hpp"

#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigDef.hpp"
#include "Slic3r/Domain/Constants.hpp"
#include "Slic3r/Domain/GCodeFlavor.hpp"
#include "Slic3r/Domain/Percentage.hpp"
#include "Slic3r/Domain/TemplateUtils.hpp"
#include "libslic3r/HwConfigUtils.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <type_traits>

namespace Slic3r::Biz::Slicing {

namespace {

/**
 * @brief The numbers of a numeric value, one per element of a vector. A percentage is taken by
 * its number. Unset optional values are skipped.
 */
std::vector<double> config_numbers(const Domain::ConfigValue& value)
{
    std::vector<double> result;
    const auto append = [&result]<typename T>(const T& number)
    {
        if constexpr (std::is_same_v<T, int> || std::is_same_v<T, double>) {
            result.push_back(static_cast<double>(number));
        } else if constexpr (std::is_same_v<T, std::optional<int>>) {
            if (number.has_value()) {
                result.push_back(static_cast<double>(*number));
            }
        } else if constexpr (std::is_same_v<T, Domain::Percentage>) {
            result.push_back(number.value);
        } else if constexpr (std::is_same_v<T, Domain::FloatOrPercentage>) {
            result.push_back(
                number.is_percentage() ? number.percentage().value : number.float_value()
            );
        }
    };
    value.visit(
        [&append]<typename T>(const T& typed_value)
        {
            if constexpr (Domain::is_std_vector_v<T>) {
                if constexpr (!std::is_same_v<T, std::vector<bool>>) {
                    for (const auto& element : typed_value) {
                        append(element);
                    }
                }
            } else {
                append(typed_value);
            }
        }
    );
    return result;
}

/** @brief Whether a boolean value, or any element of a boolean vector, is set. */
bool config_any_true(const Domain::ConfigValue& value)
{
    return value.visit(
        []<typename T>(const T& typed_value)
        {
            if constexpr (std::is_same_v<T, bool>) {
                return typed_value;
            } else if constexpr (std::is_same_v<T, std::vector<bool>>) {
                return std::ranges::find(typed_value, true) != typed_value.end();
            } else {
                return false;
            }
        }
    );
}

// Values that 2.x rejected unless they are greater than zero. Zero or less makes the flow or the
// extruder clearance collapse.
constexpr std::array positive_keys{
    "bridge_flow_ratio",
    "extrusion_multiplier",
    "extruder_clearance_radius",
    "extruder_clearance_height",
};

// The settings of the wipe tower, the ones the editor disables without a wipe tower. The wipe tower
// extruder is not one of them, the extruders of the print depend on it.
constexpr std::array wipe_tower_keys{
    "wipe_tower_width",
    "wipe_tower_brim_width",
    "wipe_tower_cone_angle",
    "wipe_tower_extra_spacing",
    "wipe_tower_extra_flow",
    "wipe_tower_bridging",
    "wipe_tower_no_sparse_layers",
    "wipe_tower_max_purge_speed",
    "wipe_tower_deretraction_spread_ratio",
    "wipe_tower_acceleration",
    "single_extruder_multi_material_priming",
};

/** @brief The enum values of a value, one per element of a vector. */
std::vector<int> config_enum_values(const Domain::ConfigValue& value)
{
    return value.visit(
        []<typename T>(const T& typed_value) -> std::vector<int>
        {
            if constexpr (std::is_same_v<T, Domain::EnumWrapper>) {
                return {typed_value.value()};
            } else if constexpr (std::is_same_v<T, Domain::EnumVectorWrapper>) {
                return typed_value.values();
            } else {
                return {};
            }
        }
    );
}

/**
 * @brief The elements of a value per material slot, by their slot: the value itself if it is not
 * a vector of more than one element.
 */
std::vector<Domain::ConfigValue> config_elements(const Domain::ConfigValue& value)
{
    std::vector<Domain::ConfigValue> result{value.visit(
        []<typename T>(const T& typed_value) -> std::vector<Domain::ConfigValue>
        {
            std::vector<Domain::ConfigValue> elements;
            if constexpr (std::is_same_v<T, Domain::EnumVectorWrapper>) {
                for (const int element : typed_value.values()) {
                    elements.emplace_back(
                        Domain::EnumWrapper{element, typed_value.type(), typed_value.def()}
                    );
                }
            } else if constexpr (Domain::is_std_vector_v<T>) {
                for (const auto& element : typed_value) {
                    elements.emplace_back(typename T::value_type{element});
                }
            }
            return elements;
        }
    )};
    if (result.size() <= 1) {
        return {value};
    }
    return result;
}

/** @brief Whether the print uses the material slot @p slot. */
bool is_used_slot(const ValidationContext& context, const std::size_t slot)
{
    return context.used_slots.empty()
        || std::ranges::find(context.used_slots, slot) != context.used_slots.end();
}

/** @brief The 0-based tool of the material slot @p slot. */
std::size_t slot_tool(const ValidationContext& context, const std::size_t slot)
{
    return slot < context.slot_tools.size() ? context.slot_tools[slot] : slot;
}

/** @brief The elements of some values that are checked, see checked_elements(). */
struct CheckedElements
{
    // The checked material slots, a single 0 when the values are checked as a whole.
    std::vector<std::size_t> slots;
    // The elements of each checked slot, one per value.
    std::vector<std::vector<Domain::ConfigValue>> elements;
    // Whether the values differ between the slots: an override set them, the tools are reported.
    bool per_tool{false};
};

/**
 * @brief The checked elements of @p values, paired by their slots: of settings per material slot
 * the elements of the used slots, the whole values otherwise. A single element applies to every
 * slot.
 */
CheckedElements checked_elements(
    const std::vector<std::pair<const std::string*, const Domain::ConfigValue*>>& values,
    const ValidationContext& context
)
{
    CheckedElements result;
    const bool per_slot{std::ranges::all_of(
        values,
        [](const auto& key_value)
        {
            const Domain::ConfigItemDef* def{
                Domain::find_def(*key_value.first, Domain::PrinterTechnology::FFF)
            };
            return def != nullptr && Domain::is_defined_per_material_slot(*def);
        }
    )};
    std::vector<std::vector<Domain::ConfigValue>> elements;
    std::size_t count{1};
    if (per_slot) {
        for (const auto& [key, value] : values) {
            elements.push_back(config_elements(*value));
            count = std::max(count, elements.back().size());
        }
    }
    if (!per_slot || count == 1) {
        // A single slot with the whole values.
        std::vector<Domain::ConfigValue> whole_values;
        for (const auto& [key, value] : values) {
            whole_values.push_back(*value);
        }
        result.slots.push_back(0);
        result.elements.push_back(std::move(whole_values));
        return result;
    }
    for (const std::vector<Domain::ConfigValue>& value_elements : elements) {
        result.per_tool = result.per_tool
            || std::ranges::adjacent_find(value_elements, std::not_equal_to{})
                != value_elements.end();
    }
    for (std::size_t slot{0}; slot < count; ++slot) {
        if (!is_used_slot(context, slot)) {
            continue;
        }
        std::vector<Domain::ConfigValue> slot_elements;
        for (const std::vector<Domain::ConfigValue>& value_elements : elements) {
            // A single value applies to every slot.
            slot_elements.push_back(
                value_elements.size() == 1 ?
                    value_elements.front() :
                    value_elements.at(std::min(slot, value_elements.size() - 1))
            );
        }
        result.slots.push_back(slot);
        result.elements.push_back(std::move(slot_elements));
    }
    return result;
}

/**
 * @brief Finds the invalid checked elements of @p values (see checked_elements()).
 *
 * @param is_invalid Whether the elements of a slot, one per value, are invalid.
 * @return Nothing if no checked element is invalid. Otherwise the tools of the invalid elements
 * when the values differ between the tools, else no tool.
 */
template <typename IsInvalid>
std::optional<std::vector<std::size_t>> find_invalid_tools(
    const std::vector<std::pair<const std::string*, const Domain::ConfigValue*>>& values,
    const ValidationContext& context,
    IsInvalid is_invalid
)
{
    const CheckedElements checked{checked_elements(values, context)};
    std::optional<std::vector<std::size_t>> result;
    for (std::size_t index{0}; index < checked.slots.size(); ++index) {
        if (!is_invalid(checked.elements[index])) {
            continue;
        }
        if (!result) {
            result.emplace();
        }
        if (checked.per_tool) {
            const std::size_t tool{slot_tool(context, checked.slots[index])};
            if (std::ranges::find(*result, tool) == result->end()) {
                result->push_back(tool);
            }
        }
    }
    return result;
}

/** @brief find_invalid_tools() of a single value. */
template <typename IsInvalid>
std::optional<std::vector<std::size_t>> find_invalid_tools(
    const std::string& key,
    const Domain::ConfigValue& value,
    const ValidationContext& context,
    IsInvalid is_invalid
)
{
    return find_invalid_tools(
        {{&key, &value}},
        context,
        [&is_invalid](const std::vector<Domain::ConfigValue>& elements)
        { return is_invalid(elements.front()); }
    );
}

/**
 * @brief Whether a fill pattern fills the volume at 100 % density: whether it is one of the top
 * fill patterns, as 2.x decided it.
 */
bool is_solid_fill_pattern(const int pattern)
{
    static const Domain::EnumValueDefs solid_patterns{
        Domain::find_def("top_fill_pattern", Domain::PrinterTechnology::FFF)
            ->init_fn()
            .get<Domain::EnumWrapper>()
            .def()
    };
    return std::ranges::any_of(
        solid_patterns,
        [pattern](const Domain::EnumValueDef& solid) { return solid.enum_value == pattern; }
    );
}

/**
 * @brief Checks the fill pattern at a full fill density, the error is appended to @p errors.
 *
 * The values of the slots are paired by their index; a single value applies to every slot.
 */
void validate_fill_density(
    const ConfigValues& values,
    const ConfigValues* parent,
    const std::optional<Domain::ObjectID>& model_object_id,
    const ValidationContext& context,
    std::vector<Error>& errors
)
{
    static const std::string density_key{"fill_density"};
    static const std::string pattern_key{"fill_pattern"};
    const auto density{values.find(density_key)};
    const auto pattern{values.find(pattern_key)};
    if (density == values.end() || pattern == values.end()) {
        return;
    }
    if (parent != nullptr) {
        const auto parent_density{parent->find(density_key)};
        const auto parent_pattern{parent->find(pattern_key)};
        if (parent_density != parent->end()
            && parent_pattern != parent->end()
            && parent_density->second == density->second
            && parent_pattern->second == pattern->second)
        {
            return;
        }
    }
    const std::optional<std::vector<std::size_t>> invalid_tools{find_invalid_tools(
        {{&density_key, &density->second}, {&pattern_key, &pattern->second}},
        context,
        [](const std::vector<Domain::ConfigValue>& elements)
        {
            const std::vector<double> densities{config_numbers(elements[0])};
            const std::vector<int> patterns{config_enum_values(elements[1])};
            return !densities.empty()
                && !patterns.empty()
                && std::abs(densities.front() - 100.) < Domain::EPSILON
                && !is_solid_fill_pattern(patterns.front());
        }
    )};
    if (invalid_tools) {
        errors.push_back(
            Error{
                .code            = ErrorCode::FillPatternNotSolid,
                .item_keys       = {pattern_key, density_key},
                .model_object_id = model_object_id,
                .tool_indices    = *invalid_tools,
            }
        );
    }
}

/** @brief Whether @p key is a setting of a feature the print does not use. */
bool is_unused(const std::string& key, const ValidationContext& context)
{
    return !context.wipe_tower && std::ranges::find(wipe_tower_keys, key) != wipe_tower_keys.end();
}

/**
 * @brief The absolute values of a value of floats or percentages, one per element of a vector.
 * A percentage is taken of @p ratio_over.
 */
std::vector<double>
config_absolute_numbers(const Domain::ConfigValue& value, const double ratio_over)
{
    std::vector<double> result;
    const auto append = [&result, ratio_over](const Domain::FloatOrPercentage& number)
    { result.push_back(number.get_abs_value(ratio_over)); };
    value.visit(
        [&append]<typename T>(const T& typed_value)
        {
            if constexpr (std::is_same_v<T, Domain::FloatOrPercentage>) {
                append(typed_value);
            } else if constexpr (std::is_same_v<T, std::vector<Domain::FloatOrPercentage>>) {
                std::ranges::for_each(typed_value, append);
            }
        }
    );
    return result;
}

} // namespace

void validate_config_values(
    const ConfigValues& values,
    const ConfigValues* parent,
    const std::optional<Domain::ObjectID>& model_object_id,
    const ValidationContext& context,
    std::vector<Error>& errors
)
{
    for (const auto& [key, value] : values) {
        if (is_unused(key, context)) {
            continue;
        }
        if (parent != nullptr) {
            const auto parent_it{parent->find(key)};
            if (parent_it != parent->end() && parent_it->second == value) {
                continue;
            }
        }
        const Domain::ConfigItemDef* def{Domain::find_def(key, Domain::PrinterTechnology::FFF)};
        if (def == nullptr) {
            continue;
        }
        const bool must_be_positive{std::ranges::find(positive_keys, key) != positive_keys.end()};
        const auto not_positive_tools{find_invalid_tools(
            key,
            value,
            context,
            [must_be_positive](const Domain::ConfigValue& element)
            {
                return must_be_positive
                    && std::ranges::any_of(
                           config_numbers(element),
                           [](const double number) { return !(number > 0.); }
                    );
            }
        )};
        if (not_positive_tools) {
            errors.push_back(
                Error{
                    .code            = ErrorCode::ValueNotPositive,
                    .item_keys       = {key},
                    .model_object_id = model_object_id,
                    .tool_indices    = *not_positive_tools,
                }
            );
            continue;
        }
        const auto out_of_range_tools{find_invalid_tools(
            key,
            value,
            context,
            [def](const Domain::ConfigValue& element)
            { return !Domain::is_in_range(*def, element); }
        )};
        if (out_of_range_tools) {
            errors.push_back(
                Error{
                    .code            = ErrorCode::ValueOutOfRange,
                    .item_keys       = {key},
                    .model_object_id = model_object_id,
                    .payload         = ValueOutOfRangeErrorPayload{def->min, def->max},
                    .tool_indices    = *out_of_range_tools,
                }
            );
        }
    }
    validate_fill_density(values, parent, model_object_id, context, errors);
}

std::vector<Error> validate_print_config(
    const ConfigValues& print_values,
    const Domain::Preset::HwPrinterConfig& hw_config,
    const ValidationContext& context
)
{
    using Domain::GCodeFlavor;

    std::vector<Error> errors;
    validate_config_values(print_values, nullptr, std::nullopt, context, errors);

    // A full configuration has all the values, an empty one is not to be found in it.
    const auto value = [&print_values](const std::string& key)
    {
        const auto it{print_values.find(key)};
        return it != print_values.end() ? it->second : Domain::ConfigValue{};
    };

    const auto invalid_tools = [&value, &context](const std::string& key, const auto& is_invalid)
    { return find_invalid_tools(key, value(key), context, is_invalid); };

    if (const auto tools{invalid_tools(
            "filament_diameter",
            [](const Domain::ConfigValue& diameter)
            {
                return std::ranges::any_of(
                    config_numbers(diameter),
                    [](const double number) { return number < 1.; }
                );
            }
        )})
    {
        errors.push_back(
            Error{
                .code         = ErrorCode::FilamentDiameterTooSmall,
                .item_keys    = {"filament_diameter"},
                .tool_indices = *tools,
            }
        );
    }
    const std::vector<double> nozzle_diameters{get_nozzle_diameters(hw_config)};
    if (std::ranges::
            any_of(nozzle_diameters, [](const double diameter) { return diameter < 0.005; }))
    {
        errors.push_back(Error{ErrorCode::NozzleDiameterTooSmall});
    }

    // The other extrusion widths are checked against the nozzle by Print::validate(), the first
    // layer one by the limit of 2.x: ten times the largest nozzle diameter, a percentage of it.
    if (!nozzle_diameters.empty()) {
        const double max_nozzle_diameter{std::ranges::max(nozzle_diameters)};
        if (const auto tools{invalid_tools(
                "first_layer_extrusion_width",
                [max_nozzle_diameter](const Domain::ConfigValue& width)
                {
                    return std::ranges::any_of(
                        config_absolute_numbers(width, max_nozzle_diameter),
                        [max_nozzle_diameter](const double number)
                        { return number > 10. * max_nozzle_diameter; }
                    );
                }
            )})
        {
            errors.push_back(
                Error{
                    .code         = ErrorCode::ExcesiveExtrusionWidth,
                    .item_keys    = {"first_layer_extrusion_width"},
                    .tool_indices = *tools,
                }
            );
        }
    }

    if (invalid_tools("use_firmware_retraction", config_any_true)) {
        switch (print_values.at("gcode_flavor").get<GCodeFlavor>()) {
        case GCodeFlavor::gcfSmoothie:
        case GCodeFlavor::gcfRepRapSprinter:
        case GCodeFlavor::gcfRepRapFirmware:
        case GCodeFlavor::gcfMarlinLegacy:
        case GCodeFlavor::gcfMarlinFirmware:
        case GCodeFlavor::gcfMachinekit:
        case GCodeFlavor::gcfRepetier:
        case GCodeFlavor::gcfKlipper:
            break;
        default:
            // The others, Prusa Buddy among them, have no firmware retraction: no configuration
            // of a Buddy printer (MINI, MK4, XL, CORE One) enables FWRETRACT, and Buddy does not
            // implement G10 and G11 as retractions. The G-code would not retract.
            errors.push_back(
                Error{
                    ErrorCode::FirmwareRetractionGCodeFlavor,
                    {"use_firmware_retraction", "gcode_flavor"}
                }
            );
        }
        // The wipe of a filament override counts too, unlike in 2.x, which read only the wipe
        // of the printer: the conflict is the same when the filament is printed.
        if (const auto tools{invalid_tools("wipe", config_any_true)}) {
            errors.push_back(
                Error{
                    .code         = ErrorCode::FirmwareRetractionWithWipe,
                    .item_keys    = {"use_firmware_retraction", "wipe"},
                    .tool_indices = *tools,
                }
            );
        }
    }
    return errors;
}

} // namespace Slic3r::Biz::Slicing
