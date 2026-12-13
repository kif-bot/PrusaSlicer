#pragma once

#include <cstddef>

#include "Slic3r/Domain/Preset/Types.hpp"

namespace Slic3r::Biz::Preset {
class PresetInteractor;
struct DeletedUserPreset;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::App {

class Navigator;
struct AppSettingsAdvanced;

/**
 * @brief Removes the favorites of the deleted preset @p deleted from @p settings: a printer
 * preset with the printer configuration it was made a favorite in, a material preset by its root
 * id and by the ids of its variants (as earlier versions stored them). A copy of the preset that
 * another project keeps has the same ids, so it is no longer a favorite either.
 */
void remove_favorites_of_deleted_preset(
    AppSettingsAdvanced& settings,
    const Biz::Preset::DeletedUserPreset& deleted
);

/**
 * @brief The action of the "Delete preset" button of the printer, print and material settings
 * dialogs: asks the user to confirm, then deletes the selected user preset of @p kind in
 * @p slot_index (see Biz::Preset::PresetInteractor::delete_user_preset()), and tells the user
 * why when it is not deleted. A deleted preset is no longer a favorite, see
 * remove_favorites_of_deleted_preset().
 * @param has_unsaved_changes Whether the preset has unsaved changes, which are lost.
 */
void delete_user_preset(
    Navigator& navigator,
    Biz::Preset::PresetInteractor& preset_interactor,
    Domain::Preset::PresetKind kind,
    size_t slot_index,
    bool has_unsaved_changes
);

} // namespace Slic3r::App
