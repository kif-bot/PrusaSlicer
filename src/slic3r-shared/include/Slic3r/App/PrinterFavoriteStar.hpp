#pragma once

#include <optional>

namespace Slic3r::Domain::Preset {
struct HwPrinterConfig;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::Preset {
class PresetInteractor;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::App {

struct AppSettingsAdvanced;

/**
 * @brief The state of the favorite star of a printer of the printer list, whose printer
 * configuration is @p printer: whether the printer favorite of
 * Biz::Preset::PresetInteractor::printer_favorite_of() is one in that printer configuration.
 * @return None when the printer has no star, as it has no such printer favorite.
 */
std::optional<bool> printer_favorite_star(
    const AppSettingsAdvanced& settings,
    const Biz::Preset::PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer
);

/**
 * @brief Clicks the favorite star of a printer of the printer list, whose printer configuration
 * is @p printer: the printer favorite of Biz::Preset::PresetInteractor::printer_favorite_of()
 * becomes one in that printer configuration, or stops being one there. Its other printer
 * configurations, such as the INDX 4T of an INDX 8T, stay as they are.
 * @return The new state of the star, see printer_favorite_star(); none, and nothing changed,
 * when the printer has no star.
 */
std::optional<bool> toggle_printer_favorite_star(
    AppSettingsAdvanced& settings,
    const Biz::Preset::PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer
);

} // namespace Slic3r::App
