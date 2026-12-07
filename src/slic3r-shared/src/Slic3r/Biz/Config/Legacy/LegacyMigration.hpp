#pragma once

#include "Slic3r/Biz/Config/Legacy/PrintConfig.hpp"
#include "Slic3r/Semver.hpp"

#include <boost/optional.hpp>

namespace Slic3rLegacy {

// Converts the values of a configuration written by PrusaSlicer < 3.0.0 to what they mean in
// PrusaSlicer 3.0.0, before the configuration is converted to the new format. Used for every legacy
// source: 3MF and G-code projects and INI files.
void handle_legacy_project_loaded(
    DynamicPrintConfig& config,
    const boost::optional<Slic3r::Semver>& prusaslicer_generator_version
);

} // namespace Slic3rLegacy
