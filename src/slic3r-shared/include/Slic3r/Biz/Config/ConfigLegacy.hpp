#pragma once
#include <set>
#include <string>
#include <optional>
#include <utility>
#include <vector>

#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

namespace Slic3rLegacy { class DynamicPrintConfig; }

namespace Slic3r::Biz {

struct LegacyHwToolConfig
{
    std::optional<bool> nozzle_high_flow;
    std::optional<double> nozzle_diameter;
};

using LegacyHwToolConfigs = std::vector<LegacyHwToolConfig>;

/**
 * @brief A set of metadata extracted from Slic3rLegacy::DynamicPrintConfig used to create related
 * HwPrintConfig.
 */
struct LegacyPresetMetadata
{
    Domain::PrinterTechnology technology;
    std::string printer_model;
    std::string printer_notes;
    LegacyHwToolConfigs tools;
    std::string printer_settings_id;
    std::string print_settings_id;
    std::vector<std::string> material_settings_id;
    // The parent preset of the printer preset (`inherits` of a preset, the last value of
    // `inherits_cummulative` of a project or a configuration).
    std::string printer_inherits;
    // A multi-material printer with a single nozzle: an extruder per filament.
    bool single_extruder_multi_material{false};
    // The G-code inserted before every tool change, decoded (real newlines).
    std::string toolchange_gcode;
};

// Loads config from INI / GCODE / BGCODE produced by PrusaSlicer < 3.0.0 and converts
// all matching keys into the provided ConfigBox.
// May throw!
Domain::ConfigPack load_config_from_legacy_file(const std::string& filename);

// When consumed_keys is given, every legacy key whose value was written into the new config is
// inserted into it.
Domain::ConfigPack convert_dynamic_print_config_to_new(
    Slic3rLegacy::DynamicPrintConfig& cfg, std::set<std::string>* consumed_keys = nullptr
);
// The keys of a legacy FFF / SLA configuration that the conversion reads (without the overrides).
const std::vector<std::string>& legacy_config_keys(Domain::PrinterTechnology technology);
// The overrides of a legacy FFF filament / SLA material: each legacy key with the option of
// PrusaSlicer 3.0 it overrides (filament_retract_length -> retract_length).
std::vector<std::pair<std::string, std::string>> legacy_override_keys(Domain::PrinterTechnology technology);
// The extrusion widths that the conversion of a legacy config makes absolute when in percent (of
// the layer height, of the first layer height for first_layer_extrusion_width).
const std::vector<std::string>& legacy_extrusion_width_keys();
LegacyPresetMetadata extract_legacy_preset_metadata(Slic3rLegacy::DynamicPrintConfig& cfg);
void fill_config_box_from_legacy(const Slic3rLegacy::DynamicPrintConfig& cfg, Domain::ConfigBox& box);

// The following only works for volume and object settings.
Slic3rLegacy::DynamicPrintConfig convert_box_to_dynamic_print_config(const Domain::ConfigBox& box);

// Export the config in the old format.
std::string serialize_as_legacy_config(
    const Domain::ConfigPack& config_pack,
    const Domain::Preset::HwPrinterConfig& hw_config
);

} // namespace Slic3r::Biz
