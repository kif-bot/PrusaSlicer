#pragma once

#include "Slic3r/Domain/IConfigPackFDMViewer.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"
#include "Slic3r/Domain/ConfigBoxesSLA.hpp"
#include "Slic3r/Domain/MacroOverrides.hpp"
#include "Slic3r/Domain/VirtualExtruder.hpp"

namespace Slic3r::Domain {

struct ConfigPackFDM : public IConfigPackFDMViewer
{
    explicit ConfigPackFDM(const int extruder_count);
    ConfigPackFDM();

    Domain::PrinterSettings printer;
    Domain::PrintSettings print;
    std::vector<Domain::ToolPrintSettings> tool;
    std::vector<Domain::FilamentSettings> filament;
    Domain::ProjectSettings project;
    Domain::VirtualExtruders virtual_extruders;
    Domain::MacroOverridesMapFDM macro_overrides;

    bool operator==(const ConfigPackFDM& other) const;

    const PrinterSettings& get_printer() const override;
    const PrintSettings& get_print() const override;
    const ToolPrintSettings& get_tool(size_t index) const override;
    const FilamentSettings& get_filament(size_t index) const override;
    const size_t tool_size() const override;
    const size_t filament_size() const override;
    const MacroOverridesMapFDM& get_macro_overrides() const override;

    FindResult contains(const std::string& key, size_t slot);
    ConstFindResult contains(const std::string& key, size_t slot) const;
    void resize_tool_parity_items(int extruder_count, bool ensure_down_size_only);
};

struct ConfigPackSLA
{
    Domain::SLAPrinterSettings sla_printer_settings;
    Domain::SLAMaterialSettings sla_material_settings;
    Domain::SLAPrintSettings sla_print_settings;
    Domain::SLAProjectSettings sla_project_settings;
    Domain::MacroOverridesMapSLA macro_overrides;

    bool operator==(const ConfigPackSLA&) const = default;

    FindResult contains(const std::string& key);
    ConstFindResult contains(const std::string& key) const;
};

using ConfigPack = std::variant<ConfigPackFDM, ConfigPackSLA>;

/**
 * @brief Fits the value of an item with tool parity (ConfigItemDef::require_tool_parity) to the
 * tool count: values over the count are dropped, missing values repeat the given ones.
 *
 * @return False if the value cannot be fitted as it is empty and there is no value to repeat,
 * the item is left unchanged then.
 */
bool fit_to_tool_count(ConfigItem& item, std::size_t tool_count);

/**
 * @brief Adds the vase mode layer (make_vase_mode_layer()) when spiral vase is set as a print
 * value, as the vase mode of the desktop app does. An existing vase mode layer is kept.
 *
 * Spiral vase needs one perimeter, no infill, no top solid layers and no supports. The vase mode
 * layer sets them; a print value alone, from a configuration file, a 3MF project, the command line
 * or a plugin, would slice with the other print values, and the spiral would be left out on every
 * layer they make incompatible.
 *
 * @return True if spiral vase is set as a print value.
 */
bool apply_vase_mode_layer(ConfigPackFDM& config_pack);
} // namespace Slic3r::Domain
