#include "Slic3r/App/PrinterFavoriteStar.hpp"

#include "Slic3r/App/AppSettingsAdvanced.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"

namespace Slic3r::App {

std::optional<bool> printer_favorite_star(
    const AppSettingsAdvanced& settings,
    const Biz::Preset::PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer
)
{
    const std::optional<Biz::Preset::FavoritePrinter> favorite =
        preset_interactor.printer_favorite_of(printer);
    if (!favorite) {
        return std::nullopt;
    }
    return settings
        .contains_printer_favorite_preset(favorite->printer_preset_id, favorite->hw_config_id);
}

std::optional<bool> toggle_printer_favorite_star(
    AppSettingsAdvanced& settings,
    const Biz::Preset::PresetInteractor& preset_interactor,
    const Domain::Preset::HwPrinterConfig& printer
)
{
    const std::optional<Biz::Preset::FavoritePrinter> favorite =
        preset_interactor.printer_favorite_of(printer);
    if (!favorite) {
        return std::nullopt;
    }
    // All printer configurations of the printer preset, for a favorite of an older version which
    // is one in all of them.
    settings.toggle_printer_favorite_preset(
        favorite->printer_preset_id,
        favorite->hw_config_id,
        preset_interactor.printer_preset_config_ids(favorite->printer_preset_id)
    );
    return settings
        .contains_printer_favorite_preset(favorite->printer_preset_id, favorite->hw_config_id);
}

} // namespace Slic3r::App
