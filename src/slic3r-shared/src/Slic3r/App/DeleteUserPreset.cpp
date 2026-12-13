#include "Slic3r/App/DeleteUserPreset.hpp"

#include <string>

#include <fmt/format.h>

#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/AppSettingsAdvanced.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/Navigator.hpp"

namespace Slic3r::App {

namespace {

/** @brief The name of the selected preset in @p list, empty when none is selected. */
std::string selected_name(const Biz::Preset::PresetItemObservableList& list)
{
    const size_t index = list.selected_index();
    if (index == Domain::INVALID_ID || index >= list.items().size()) {
        return {};
    }
    return list.items().at(index).name;
}

} // namespace

void remove_favorites_of_deleted_preset(
    AppSettingsAdvanced& settings,
    const Biz::Preset::DeletedUserPreset& deleted
)
{
    if (Domain::Preset::is_printer(deleted.kind)) {
        settings.remove_printer_favorite_presets(deleted.ids);
    } else if (Domain::Preset::is_material(deleted.kind)) {
        settings.remove_material_favorite_presets(deleted.ids);
    }
}

void delete_user_preset(
    Navigator& navigator,
    Biz::Preset::PresetInteractor& preset_interactor,
    Domain::Preset::PresetKind kind,
    size_t slot_index,
    bool has_unsaved_changes
)
{
    if (!preset_interactor.can_delete_user_preset(kind, slot_index)) {
        return;
    }
    const std::string name = Domain::Preset::is_printer(kind) ?
        selected_name(preset_interactor.printer_presets()) :
        Domain::Preset::is_print(kind) ?
        selected_name(preset_interactor.print_presets()) :
        selected_name(preset_interactor.material_presets().at(slot_index));

    std::string text = fmt::format(
        // TRN Question of the "Delete preset" button of a printer, print or material settings dialog. The {} is the name of the user preset.
        fmt::runtime(Biz::_u8L("Delete the user preset \"{}\"?")),
        name
    );
    text += "\n\n";
    // TRN Part of the question of the "Delete preset" button.
    text += Biz::_u8L("Open projects which use it keep their own copy of it.");
    if (has_unsaved_changes) {
        text += "\n";
        // TRN Part of the question of the "Delete preset" button, when the preset is modified.
        text += Biz::_u8L("Its unsaved changes are lost.");
    }
    text += "\n";
    // TRN Part of the question of the "Delete preset" button.
    text += Biz::_u8L("This action is not reversible.");

    navigator.yes_no_cancel(
        // TRN Title of the question of the "Delete preset" button.
        Biz::_u8L("Delete preset"),
        text,
        [&preset_interactor, kind, slot_index]
        {
            const tl::expected<Biz::Preset::DeletedUserPreset, std::string> deleted =
                preset_interactor.delete_user_preset(kind, slot_index);
            if (deleted.has_value()) {
                // In memory, as the star buttons change them; the settings are saved with the
                // others.
                remove_favorites_of_deleted_preset(
                    AppServices::instance().app_config().app_settings_advanced(),
                    *deleted
                );
            } else {
                AppServices::instance().dialog_manager().show_error_dialog(
                    deleted.error(),
                    // TRN Title of the error of the "Delete preset" button.
                    Biz::_u8L("Deleting the preset failed")
                );
            }
        },
        nullptr,
        [] {},
        Navigator::AcceptCancelButtons
    );
}

} // namespace Slic3r::App
