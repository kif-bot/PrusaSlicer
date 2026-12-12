#pragma once

#include <cstddef>

#include "Slic3r/Domain/Preset/Types.hpp"

namespace Slic3r::Biz::Preset {
class PresetInteractor;
} // namespace Slic3r::Biz::Preset

namespace Slic3r::App {

class Navigator;

/**
 * @brief The action of the "Delete preset" button of the printer, print and material settings
 * dialogs: asks the user to confirm, then deletes the selected user preset of @p kind in
 * @p slot_index (see Biz::Preset::PresetInteractor::delete_user_preset()), and tells the user
 * why when it is not deleted.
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
