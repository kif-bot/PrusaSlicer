#pragma once

#include <optional>
#include <string_view>

namespace Slic3r::Domain {

/**
 * @brief Why a configuration option of earlier PrusaSlicer versions was removed, nothing for any
 * other key.
 *
 * A configuration, preset or project which still has such an option loads without it: the value
 * is ignored and the reason is logged.
 */
std::optional<std::string_view> removed_config_option_reason(std::string_view key);

} // namespace Slic3r::Domain
