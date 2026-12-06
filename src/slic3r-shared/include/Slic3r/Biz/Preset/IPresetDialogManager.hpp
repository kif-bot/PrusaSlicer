#pragma once

#include "PresetDiffOperation.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/Preset/Types.hpp"

namespace Slic3r::Biz::Preset {

struct PresetSelectionNames;
class PresetInteractor;

struct PresetSwitchKindId
{
    Domain::Preset::PresetKind kind;
    std::optional<size_t> id{std::nullopt};

    bool operator<(const PresetSwitchKindId& other) const
    {
        if (kind == other.kind) {
            if (id && other.id) {
                return id.value() < other.id.value();
            }
            return false; //?
        }
        return uint8_t(kind) < uint8_t(other.kind);
    }

    bool operator==(const PresetSwitchKindId& other) const
    {
        const bool equal_ids = (id && other.id && id.value() == other.id.value()) || (!id && !other.id);
        return kind == other.kind && equal_ids;
    }
};

class IPresetDialogManager
{
public:
    IPresetDialogManager()          = default;
    virtual ~IPresetDialogManager() = default;

    using PresetsSwitchStates = std::map<PresetSwitchKindId, PresetSwitchState>;
    using NamesPerKindMap = std::map<Domain::Preset::PresetKind, std::vector<std::string>>;
    using SlotsPerKindMap     = std::map<Domain::Preset::PresetKind, std::vector<size_t>>;

    virtual PresetsSwitchStates show_unsaved_changes_dialog(
        const std::string& dialog_name,
        const Domain::ConfigPack& config_original,
        const Domain::ConfigPack& config_selected,
        Domain::ConfigPack* config_new_selected,
        const PresetSelectionNames& preset_names,
        const PresetSelectionNames& preset_names_new,
        const PresetInteractor& preset_interactor,
        bool new_printer_has_multiple_extruders = false
    ) = 0;

    virtual std::string show_save_dialog(
        Domain::Preset::PresetKind kind,
        const std::string& original_name,
        const PresetInteractor& preset_interactor
    ) = 0;

    /**
     * @brief Asks for the names of the print preset and of the tool print and material presets
     * to save with it, an empty name for a preset not to save.
     *
     * @param slots_saved_with_print The tool print and material presets which do not apply to
     * the print preset as saved. If the print preset is saved, these are saved with it.
     */
    virtual NamesPerKindMap show_save_print_tool_dialog(
        const NamesPerKindMap& original_names_per_kind,
        const SlotsPerKindMap& slots_saved_with_print,
        const PresetInteractor& preset_interactor
    ) = 0;

    /**
     * @brief Tells that a preset could not be saved, @p message says which one and why.
     */
    virtual void show_save_error(const std::string& message) = 0;
};
} // namespace Slic3r::Biz::Preset
