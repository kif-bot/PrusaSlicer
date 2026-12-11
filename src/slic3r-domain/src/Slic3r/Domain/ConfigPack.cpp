#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/FullConfigFDM.hpp"

namespace Slic3r::Domain {

using ConfigBoxRefs      = std::vector<std::reference_wrapper<ConfigBox>>;
using ConstConfigBoxRefs = std::vector<std::reference_wrapper<const ConfigBox>>;

static void
ensure_tool_parity(Domain::MutBoxRef& box, int extruder_count, bool ensure_down_size_only)
{
    for (ConfigItem& item : box.get().items.all_items()) {
        item.visit(
            [&](auto& value)
            {
                if (!item.def().require_tool_parity) {
                    return;
                }
                using Type = std::remove_cvref_t<decltype(value)>;
                if constexpr (Domain::is_std_vector_v<Type>) {
                    if (ensure_down_size_only) {
                        ASSERT(extruder_count <= value.size());
                    }
                    value.resize(extruder_count);
                }
            }
        );
    }
}

bool fit_to_tool_count(ConfigItem& item, const std::size_t tool_count)
{
    ASSERT(item.def().require_tool_parity);
    return item.visit(
        [tool_count]<typename T>(T& value) -> bool
        {
            if constexpr (is_std_vector_v<T>) {
                if (value.empty()) {
                    return tool_count == 0;
                }
                const std::size_t original_size{value.size()};
                value.reserve(tool_count);
                while (value.size() < tool_count) {
                    const typename T::value_type repeated{
                        value[(value.size() - original_size) % original_size]
                    };
                    value.push_back(repeated);
                }
                value.resize(tool_count);
                return true;
            } else {
                PANIC("Only types of std::vector<T> can have require_tool_parity set to true");
            }
        }
    );
}

ConfigPackFDM::ConfigPackFDM(const int extruder_count) :
    tool{std::vector<Domain::ToolPrintSettings>(extruder_count)},
    filament{std::vector<Domain::FilamentSettings>(extruder_count)}
{
    resize_tool_parity_items(extruder_count, false);
}

void ConfigPackFDM::resize_tool_parity_items(int extruder_count, bool ensure_down_size_only)
{
    for (auto& box_or_boxes : as_mut_boxes(*this)) {
        std::visit(
            Domain::overloaded{
                [&](Domain::MutBoxRef& box)
                { ensure_tool_parity(box, extruder_count, ensure_down_size_only); },
                [&](Domain::MutBoxRefs& boxes)
                {
                    for (Domain::MutBoxRef& box : boxes) {
                        ensure_tool_parity(box, extruder_count, ensure_down_size_only);
                    }
                },
                [&](Domain::MutNamedBoxRefs& boxes)
                {
                    for (auto& [_, box] : boxes) {
                        ensure_tool_parity(box, extruder_count, ensure_down_size_only);
                    }
                }
            },
            box_or_boxes
        );
    }
}

ConfigPackFDM::ConfigPackFDM() : ConfigPackFDM{1} {}

bool ConfigPackFDM::operator==(const ConfigPackFDM& other) const
{
    return printer == other.printer
        && print == other.print
        && tool == other.tool
        && filament == other.filament
        && project == other.project
        && macro_overrides == other.macro_overrides
        && virtual_extruders == other.virtual_extruders;
}

const PrinterSettings& ConfigPackFDM::get_printer() const
{
    return printer;
}

const PrintSettings& ConfigPackFDM::get_print() const
{
    return print;
}

const MacroOverridesMapFDM& ConfigPackFDM::get_macro_overrides() const
{
    return macro_overrides;
}

const ToolPrintSettings& ConfigPackFDM::get_tool(size_t index) const
{
    return tool.at(index);
}

const FilamentSettings& ConfigPackFDM::get_filament(size_t index) const
{
    return filament.at(index);
}

const size_t ConfigPackFDM::tool_size() const
{
    return tool.size();
}

const size_t ConfigPackFDM::filament_size() const
{
    return filament.size();
}

FindResult ConfigPackFDM::contains(const std::string& key, size_t slot)
{
    ASSERT(slot < tool.size());
    ASSERT(slot < filament.size());
    for (auto& box : ConfigBoxRefs{filament.at(slot), tool.at(slot), print, printer}) {
        if (auto result = box.get().find(key); result.item)
            return result;
    }
    return {};
}

ConstFindResult ConfigPackFDM::contains(const std::string& key, size_t slot) const
{
    ASSERT(slot < tool.size());
    ASSERT(slot < filament.size());
    for (const auto& box : ConstConfigBoxRefs{filament.at(slot), tool.at(slot), print, printer}) {
        if (const auto result = box.get().find(key); result.item)
            return result;
    }
    return {};
}

FindResult ConfigPackSLA::contains(const std::string& key)
{
    for (auto& box : ConfigBoxRefs{sla_material_settings, sla_print_settings, sla_printer_settings})
    {
        if (const auto result = box.get().find(key); result.item)
            return result;
    }
    return {};
}

ConstFindResult ConfigPackSLA::contains(const std::string& key) const
{
    for (const auto& box :
         ConstConfigBoxRefs{sla_material_settings, sla_print_settings, sla_printer_settings})
    {
        if (const auto result = box.get().find(key); result.item)
            return result;
    }
    return {};
}

bool apply_vase_mode_layer(ConfigPackFDM& config_pack)
{
    if (!config_pack.print.items.opt("spiral_vase").get<bool>()) {
        return false;
    }
    if (!config_pack.macro_overrides.contains(vase_mode_layer_id())) {
        config_pack.macro_overrides
            .emplace(vase_mode_layer_id(), make_vase_mode_layer(config_pack.filament.size()));
    }
    return true;
}

} // namespace Slic3r::Domain
