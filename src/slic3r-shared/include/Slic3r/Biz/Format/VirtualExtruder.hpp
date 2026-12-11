#pragma once

#include "Slic3r/Biz/VirtualExtrudersConfig.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"
#include "Slic3r/Domain/VirtualExtruder.hpp"

#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::Format::VirtualExtruder {

inline constexpr std::string_view CONFIG_FILE = "Metadata/Prusa_Slicer_full_spectrum.json";

std::string serialize_virtual_extruders_to_json(
    const std::vector<std::string>& physical_extruders_colors,
    const Domain::VirtualExtruders& virtual_extruders
);

nlohmann::json serialize_virtual_extruders_to_project_json(
    const std::vector<std::string>& physical_extruders_colors,
    const Domain::VirtualExtruders& virtual_extruders
);

/**
 * @brief The virtual extruders of a printer as a project stores them with the printer, the
 * colours of the physical extruders taken from the extruder colours of @p project_settings, one
 * per material slot, grey where none is set.
 */
nlohmann::json serialize_virtual_extruders_to_project_json(
    const Domain::ProjectSettings& project_settings,
    std::size_t material_slot_count,
    const Domain::VirtualExtruders& virtual_extruders
);

Biz::VirtualExtrudersConfig deserialize_virtual_extruders_from_json(
    const std::string& json_content
);

Domain::VirtualExtruders deserialize_virtual_extruders_from_project_json(
    const nlohmann::json& virtual_extruders_json
);

} // namespace Slic3r::Biz::Format::VirtualExtruder
