#pragma once

#include <boost/filesystem/path.hpp>

#include <functional>
#include <vector>

namespace Slic3r::Domain::Preset {
struct Bundle;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::App::Platform {
class CommandRegistry;
} // namespace Slic3r::App::Platform

// The offer of the welcome dialog to import the presets of PrusaSlicer 2.x: whether it is shown,
// and how its button starts the import. It never imports by itself.

namespace Slic3r::App::LegacyImport {

/// The app config key of "Don't show again" of the offer (bool, false by default).
inline constexpr const char* OFFER_DISMISSED_KEY = "legacy_preset_import_offer_dismissed";

/// Whether @p bundle has a user preset (one the user saved or imported), of any vendor and kind.
bool has_user_presets(const Domain::Preset::Bundle& bundle);

/**
 * @brief Whether the welcome dialog offers the import of the presets of PrusaSlicer 2.x: only when
 * the preset bundle @p bundle is loaded and has no presets of the user, the user has not dismissed
 * the offer for good (@p dismissed), and @p find_legacy_datadirs (legacy_datadir_candidates())
 * finds a data directory of PrusaSlicer 2.x with presets. @p find_legacy_datadirs searches
 * folders, so it is called only when the other conditions allow the offer.
 */
bool should_offer_legacy_preset_import(
    const Domain::Preset::Bundle* bundle,
    bool dismissed,
    const std::function<std::vector<boost::filesystem::path>()>& find_legacy_datadirs
);

/**
 * @brief Runs the command of File > Import > Import Presets from PrusaSlicer 2.9 of @p registry, as
 * its menu item does. Returns false, and runs nothing, when @p registry has no such command or the
 * command is disabled (an import is busy).
 */
bool run_legacy_preset_import_command(const Platform::CommandRegistry& registry);

/**
 * @brief The import the user asked for with the offer of the welcome dialog.
 *
 * The welcome dialog adds printers and physical printers when it is finished, and the report of an
 * import cannot open over it. So the button only records the request, and the import starts after
 * the dialog is finished and closed: its plan then sees the presets and physical printers the
 * dialog added, and its report opens at once.
 */
class DeferredLegacyPresetImport
{
public:
    enum class Outcome
    {
        /// The user did not ask for the import.
        NotRequested,
        /// The import started (its folder dialog opened).
        Started,
        /// The user asked for it, but it could not start (another import is busy).
        NotStarted,
    };

    void request()
    {
        m_requested = true;
    }

    void cancel()
    {
        m_requested = false;
    }

    bool requested() const
    {
        return m_requested;
    }

    /**
     * @brief Call it after the welcome dialog is finished and closed: calls @p start (which
     * returns whether the import started) once when the user asked for the import, and forgets the
     * request.
     */
    Outcome run(const std::function<bool()>& start);

private:
    bool m_requested{false};
};

} // namespace Slic3r::App::LegacyImport
