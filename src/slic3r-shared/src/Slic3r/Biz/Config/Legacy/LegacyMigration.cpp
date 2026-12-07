#include "Slic3r/Biz/Config/Legacy/LegacyMigration.hpp"

#include "Slic3r/Assert.hpp"
#include "Slic3r/Biz/Config/Legacy/LegacyCustomGCodesList.hpp"

#include <boost/algorithm/string/predicate.hpp>

#include <algorithm>

namespace Slic3rLegacy {

static double max_of_values(const std::vector<double>& values, double min)
{
    double result{min};
    for (double value : values) {
        result = std::max(result, value);
    }
    return result;
}

void handle_legacy_project_loaded(
    Slic3rLegacy::DynamicPrintConfig& config,
    const boost::optional<Slic3r::Semver>& prusaslicer_generator_version
) {
    if (auto* opt_start_gcode = config.option<Slic3rLegacy::ConfigOptionString>("start_gcode", false))
    {
        using namespace Slic3r::Biz::Config::Legacy;
        ASSERT(legacy_start_gcodes.size() == legacy_start_gcodes_replacements.size());
        for (std::size_t i{}; i < legacy_start_gcodes.size(); ++i) {
            const std::string& legacy{legacy_start_gcodes[i]};
            const std::string& replacement{legacy_start_gcodes_replacements[i]};
            if (opt_start_gcode->value == legacy) {
                opt_start_gcode->value = replacement;
            }
        }
    }

    if (auto* opt_toolchange_gcode = config.option<Slic3rLegacy::ConfigOptionString>("toolchange_gcode", false))
    {
        using namespace Slic3r::Biz::Config::Legacy;
        ASSERT(legacy_toolchange_gcodes.size() == legacy_toolchange_gcodes_replacements.size());
        for (std::size_t i{}; i < legacy_toolchange_gcodes.size(); ++i) {
            const std::string& legacy{legacy_toolchange_gcodes[i]};
            const std::string& replacement{legacy_toolchange_gcodes_replacements[i]};
            if (opt_toolchange_gcode->value == legacy) {
                opt_toolchange_gcode->value = replacement;
            }
        }
    }

    auto *opt_filament_change_time = config.option<Slic3rLegacy::ConfigOptionFloat>("filament_change_time", true);
    if (Slic3rLegacy::is_XL_printer(config)) {
        opt_filament_change_time->value = 4.5;
    } else {
        const Slic3rLegacy::ConfigOption* load_time   = config.option("filament_load_time", true);
        const Slic3rLegacy::ConfigOption* unload_time = config.option("filament_unload_time", true);
        double filament_change_time{};
        if (load_time && load_time->type() == Slic3rLegacy::coFloats) {
            filament_change_time +=
                max_of_values(static_cast<const Slic3rLegacy::ConfigOptionFloats*>(load_time)->values, 0.0);
        }
        if (unload_time && unload_time->type() == Slic3rLegacy::coFloats) {
            filament_change_time +=
                max_of_values(static_cast<const Slic3rLegacy::ConfigOptionFloats*>(unload_time)->values, 0.0);
        }
        opt_filament_change_time->value = filament_change_time;
    }

    const std::string printer_notes = static_cast<const Slic3rLegacy::ConfigOptionString*>(config.option("printer_notes", true))->value;
    const bool ramming_extra_params = boost::icontains(printer_notes, "RAMMING_EXTRA")
                // Before 2.9.1, the condition was tied to different keywords. We need to keep that so we don't break existing projects:
                || (boost::icontains(printer_notes, "PRINTER_MODEL_MK4") && boost::icontains(printer_notes, "MMU"));

    if (ramming_extra_params) {
        auto *opt_ramming_temperature_delta = config.option<Slic3rLegacy::ConfigOptionInt>("filament_ramming_temperature_delta", true);
        opt_ramming_temperature_delta->value = -20;

        auto *opt_enable_pressure_advance_during_ramming = config.option<Slic3rLegacy::ConfigOptionBool>("enable_pressure_advance_during_ramming", true);
        opt_enable_pressure_advance_during_ramming->value = true;

        auto *opt_filament_ramming_initial_delay = config.option<Slic3rLegacy::ConfigOptionFloat>("filament_ramming_initial_delay", true);
        opt_filament_ramming_initial_delay->value = 1.5;
    }
    if (ramming_extra_params || Slic3rLegacy::is_XL_printer(config)) {
        auto *opt_stuck_filament_detection = config.option<Slic3rLegacy::ConfigOptionBool>("stuck_filament_detection", true);
        opt_stuck_filament_detection->value = true;
    }

    if (! config.has("brim_separation")) {
        if (auto *opt_elephant_foot   = config.option<Slic3rLegacy::ConfigOptionFloat>("elefant_foot_compensation", false); opt_elephant_foot) {
            // Conversion from older PrusaSlicer which applied brim separation equal to elephant foot compensation.
            auto *opt_brim_separation = config.option<Slic3rLegacy::ConfigOptionFloat>("brim_separation", true);
            opt_brim_separation->value = opt_elephant_foot->value;
        }
    }

    // In PrusaSlicer 2.5.0-alpha2 and 2.5.0-alpha3, we introduce several parameters for Arachne that depend
    // on nozzle size . Later we decided to make default values for those parameters computed automatically
    // until the user changes them.
    if (prusaslicer_generator_version && *prusaslicer_generator_version >= *Slic3r::Semver::parse("2.5.0-alpha2") && *prusaslicer_generator_version <= *Slic3r::Semver::parse("2.5.0-alpha3")) {
        if (auto *opt_wall_transition_length = config.option<Slic3rLegacy::ConfigOptionFloatOrPercent>("wall_transition_length", false);
            opt_wall_transition_length && !opt_wall_transition_length->percent && opt_wall_transition_length->value == 0.4) {
            opt_wall_transition_length->percent = true;
            opt_wall_transition_length->value   = 100;
        }

        if (auto *opt_min_feature_size = config.option<Slic3rLegacy::ConfigOptionFloatOrPercent>("min_feature_size", false);
            opt_min_feature_size && !opt_min_feature_size->percent && opt_min_feature_size->value == 0.1) {
            opt_min_feature_size->percent = true;
            opt_min_feature_size->value   = 25;
        }
    }

    // Since PrusaSlicer 3.0.0, brim_type is the primary on/off control, and brim_width defaults to 5mm.
    if (auto* opt_brim_width = config.option<Slic3rLegacy::ConfigOptionFloat>("brim_width", false);
        opt_brim_width != nullptr && opt_brim_width->value <= 0.)
    {
        auto* opt_brim_type = config.option<Slic3rLegacy::ConfigOptionEnum<Slic3rLegacy::BrimType>>(
            "brim_type",
            true
        );
        // Zero width means brim was never printed, regardless of brim_type.
        // Set brim_type to NoBrim and brim_width to the new default so that enabling brim
        // immediately produces a visible brim.
        opt_brim_type->value  = Slic3rLegacy::btNoBrim;
        opt_brim_width->value = 5.;
    }

    // Since PrusaSlicer 3.0.0, support_material is a single enum that replaces
    // the legacy support_material + support_material_auto bool pair.
    if (const auto* opt_support_material_auto =
            config.option<Slic3rLegacy::ConfigOptionBool>("support_material_auto", false);
        opt_support_material_auto != nullptr)
    {
        auto* opt_support_material =
            config.option<Slic3rLegacy::ConfigOptionEnum<Slic3rLegacy::SupportMode>>(
                "support_material",
                false
            );

        // Since PrusaSlicer 3.0.0, the support_material + support_material_auto bool pair maps to:
        // support_material = false                                 -> none
        // support_material = true,  support_material_auto = false  -> enforcers_only
        // support_material = true,  support_material_auto = true   -> everywhere
        // handle_legacy() already mapped the bool to none/everywhere.
        if (opt_support_material->value != Slic3rLegacy::SupportMode::None
            && !opt_support_material_auto->value)
        {
            opt_support_material->value = Slic3rLegacy::SupportMode::EnforcersOnly;
        }

        config.erase("support_material_auto");
    }
    if (auto* first_layer_infill_speed{config.option<
            Slic3rLegacy::ConfigOptionFloatOrPercent>("first_layer_infill_speed", false)};
        first_layer_infill_speed != nullptr)
    {
        auto* first_layer_solid_infill_speed{config.option<
            Slic3rLegacy::ConfigOptionFloatOrPercent>("first_layer_solid_infill_speed", true)};
        first_layer_solid_infill_speed->percent = first_layer_infill_speed->percent;
        first_layer_solid_infill_speed->value = first_layer_infill_speed->value;
        first_layer_infill_speed->percent = false;
        first_layer_infill_speed->value = 0;
    }
}

} // namespace Slic3rLegacy
