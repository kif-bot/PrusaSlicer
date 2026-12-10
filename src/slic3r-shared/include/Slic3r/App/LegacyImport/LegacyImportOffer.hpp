#pragma once

#include <boost/filesystem/path.hpp>

#include <vector>

namespace Slic3r::Domain::Preset {
struct Bundle;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::App::Platform {
class CommandRegistry;
} // namespace Slic3r::App::Platform

// The offer of the welcome dialog to import the presets of PrusaSlicer 2.x: whether it is shown,
// and what its button runs. It never imports by itself.

namespace Slic3r::App::LegacyImport {

/// The app config key of "Don't show again" of the offer (bool, false by default).
inline constexpr const char* OFFER_DISMISSED_KEY = "legacy_preset_import_offer_dismissed";

/// Whether @p bundle has a user preset (one the user saved or imported), of any vendor and kind.
bool has_user_presets(const Domain::Preset::Bundle& bundle);

/**
 * @brief Whether the welcome dialog offers the import of the presets of PrusaSlicer 2.x: only while
 * the user has no presets of their own, a data directory of PrusaSlicer 2.x with presets was found
 * (@p legacy_datadirs, see legacy_datadir_candidates()), and the user has not dismissed the offer
 * for good.
 */
bool should_offer_legacy_preset_import(
    bool has_user_presets,
    const std::vector<boost::filesystem::path>& legacy_datadirs,
    bool dismissed
);

/**
 * @brief Runs the command of File > Import > Import Presets from PrusaSlicer 2.9 of @p registry, as
 * its menu item does. Returns false, and runs nothing, when @p registry has no such command or the
 * command is disabled (an import is busy).
 */
bool run_legacy_preset_import_command(const Platform::CommandRegistry& registry);

} // namespace Slic3r::App::LegacyImport
