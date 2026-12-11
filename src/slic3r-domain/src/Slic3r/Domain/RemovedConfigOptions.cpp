#include "Slic3r/Domain/RemovedConfigOptions.hpp"

namespace Slic3r::Domain {

std::optional<std::string_view> removed_config_option_reason(const std::string_view key)
{
    if (key == "post_process") {
        // Spec E06, D1 and D14.
        return "External post-processing scripts are not supported by PrusaSlicer 3.0, use "
               "G-code post-processor plugins (Lua) instead.";
    }
    return std::nullopt;
}

} // namespace Slic3r::Domain
