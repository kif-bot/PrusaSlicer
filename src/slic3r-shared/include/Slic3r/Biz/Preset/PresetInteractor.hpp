#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <tl/expected.hpp>

#include "Slic3r/Domain/Workbench.hpp"

#include "Slic3r/Biz/ISlicingInputChangedListener.hpp"
#include "Slic3r/InvokeLaterBag.hpp"
#include "Slic3r/Biz/ISelectedConfigContainerChangedListener.hpp"
#include "Slic3r/Biz/Platform/WithListeners.hpp"
#include "Slic3r/Biz/Preset/PresetInteractorProjectContext.hpp"
#include "Slic3r/Biz/Preset/PresetDiffOperation.hpp"
#include "Slic3r/Biz/Preset/PreferredMaterialTypes.hpp"
#include "Slic3r/Biz/Preset/IPresetDialogManager.hpp"
#include "Slic3r/Biz/Preset/IMacroOverridesChangedListener.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"
#include "Slic3r/Biz/ConfigBoxInteractor.hpp"
#include "Slic3r/Biz/PrintToolConfigBoxInteractor.hpp"
#include "Slic3r/Biz/OverridableCBIObservableList.hpp"
#include "Slic3r/Biz/ObjectSettingsInteractor.hpp"
#include "Slic3r/Biz/Preset/IPresetVisualGetter.hpp"
#include "Slic3r/Biz/ObservableListWithSelection.hpp"
#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"
#include "Slic3r/Biz/IConfigBoxSetter.hpp"

namespace Slic3r::Biz {
class BackupStore;
} // namespace Slic3r::Biz

namespace Slic3r::Biz::Slicing {
class SlicingInteractor;
} // namespace Slic3r::Biz::Slicing

namespace Slic3r::Biz::Preset {

namespace IO {
struct OtherPresetValues;
} // namespace IO

// Minimal interface used by NameValidator to query existing preset names.
class IPresetNameProvider
{
public:
    virtual ~IPresetNameProvider() = default;

    virtual Domain::Preset::PresetNames get_all_vendor_preset_names(
        Domain::Preset::PresetKind kind,
        const std::optional<std::string>& vendor_id = std::nullopt
    ) const = 0;

    virtual boost::filesystem::path
    selected_user_preset_path(Domain::Preset::PresetKind kind, const std::string& preset_name) const = 0;
};

class IPresetChangedListener;

class PresetInteractor;

struct PresetItem
{
    std::string id;
    /**
     * @brief Id of the root of the preset, the same for all its variants (for each nozzle, say).
     * Equal to id for a preset without variants and for a printer configuration.
     */
    std::string root_id;
    std::string name;
    std::string hw_printer_config_id;
    std::string hw_printer_config_name;
    Domain::Preset::PresetOrigin origin;
    bool hw_printer_config_runtime_only;

    bool preset_runtime_only() const;
    std::string ui_preset_name() const;
    std::string ui_hw_config_name() const;
};

using PresetItemObservableList         = ObservableListWithSelection<PresetItem>;
using PresetItemCompoundObservableList = MutableBatchObservableList<PresetItemObservableList>;

using ToolConfigItemObservableList = ObservableListWithSelection<Domain::Preset::HwToolConfigDef>;
using ToolConfigItemCompoundObservableList =
    MutableBatchObservableList<ToolConfigItemObservableList>;

using SheetConfigItemObservableList = ObservableListWithSelection<Domain::Preset::HwSheetConfigDef>;

using PresetsSwitchStates = Biz::Preset::IPresetDialogManager::PresetsSwitchStates;

using KeySet = std::set<std::string>;

struct SelectedPresetIds
{
    std::string hw_config_id;
    std::string repo_id;
    std::string vendor_id;
    std::string printer_id;
    std::string print_id;
    std::vector<std::string> tool_ids;
    std::vector<std::string> material_ids;
};

/**
 * Presets evaluated for a hw config which isn't stored in the preset bundle yet,
 * i.e. what PresetInteractor::select_external_printer_config() would store for it.
 */
struct NewHwConfigPresets
{
    Domain::Preset::HwPrinterConfig hw_config;
    /// The only entry is for hw_config.id; in the shape read by the preset project views.
    Domain::Preset::EvaluatedPrinterPresets evaluated_presets;
};

/**
 * @brief Id of the root of each variant of the material presets of @p vendor_bundles, system and
 * user ones, by the id of the variant. A root and a variant without an id are not in it, nor are
 * the variants of a root without an id. A variant id which is in two roots keeps the first one.
 */
std::map<std::string, std::string>
material_variant_root_ids(const Domain::Preset::VendorBundles& vendor_bundles);

/** @brief A favorite printer, see PresetInteractor::keep_last_selection_for_new_projects(). */
struct FavoritePrinter
{
    /** @brief Id of the printer preset, none when empty. */
    std::string printer_preset_id;
    /** @brief Id of the printer configuration it was made a favorite in, empty when not known. */
    std::string hw_config_id;
};

/** @brief The preset PresetInteractor::delete_user_preset() deleted. */
struct DeletedUserPreset
{
    Domain::Preset::PresetKind kind;
    /** @brief Ids of its root and of each of its variants, at any depth. None is empty. */
    std::set<std::string> ids;
};

/**
 * @brief What the start of the application could not restore of the printer configurations and
 * the selection stored by PresetInteractor::save_user_preset_state(), for the application to tell
 * the user.
 */
struct PresetStateRestoreReport
{
    enum class Slot
    {
        PrinterConfig,
        Printer,
        Print,
        ToolPrint,
        Material
    };

    struct NotRestoredPreset
    {
        Slot slot;
        /** @brief Index of the tool or material slot. */
        size_t index{0};
        /** @brief Name of the stored preset (its id when no name was stored). */
        std::string name;
    };

    /**
     * @brief The file of the printer configurations could not be read: why. No configuration of
     * the file is used.
     */
    std::string printer_configs_error;
    /**
     * @brief File name of the copy of that file, in the same folder. Empty when no copy could be
     * made: the file is then not overwritten in this run.
     */
    std::string printer_configs_copy;
    /** @brief Stored printer configurations which are not used in this run, but kept stored. */
    std::vector<IO::NotLoadedPrinterConfig> not_loaded_printer_configs;
    /**
     * @brief The file of the selection could not be read: why. Nothing of it is restored, and it
     * is copied (like the file of the printer configurations) before it is written again.
     */
    std::string selection_error;
    /**
     * @brief Stored presets which were not selected: each one which is not available with the
     * restored printer and the presets restored before it (the default is selected instead), and
     * each one of a tool or material slot the restored printer does not have. When the printer
     * configuration is not available, nothing else is restored.
     */
    std::vector<NotRestoredPreset> not_restored_presets;
    /** @brief The stored printer configuration was selected. */
    bool printer_config_restored{false};

    [[nodiscard]] bool empty() const
    {
        return printer_configs_error.empty()
            && not_loaded_printer_configs.empty()
            && selection_error.empty()
            && not_restored_presets.empty();
    }
};

/** @brief Result of PresetInteractor::save_user_preset_state(). */
enum class PresetStateSaveResult
{
    /** @brief Everything that changed is stored, or nothing changed. */
    Saved,
    /** @brief Something could not be stored (logged). The next call tries again. */
    Failed,
    /**
     * @brief Nothing failed, but a file was written by a newer version: it is not written, so
     * what changed in it is not stored.
     */
    NewerVersion,
};

/**
 * Manipulates presets associated with config containers.
 */
class PresetInteractor final :
    public ISelectedProjectChangedListener,
    public ISelectedConfigContainerChangedListener,
    public WithListeners<
        IPresetChangedListener,
        ISlicingInputChangedListener,
        IMacroOverridesChangedListener>,
    public IPresetNameProvider,
    public IConfigBoxSetter,
    public IPresetVisualGetter
{
public:
    PresetInteractor(
        Domain::Workbench& workbench,
        Scene::SceneInteractor& scene_interactor,
        BackupStore& backup_store,
        Slicing::SlicingInteractor& slicing_interactor
    );

    PresetInteractor(PresetInteractor&&) = default;

    /**
     * @brief Loads the preset bundle. With IO::BundlePaths::user_printer_configs, it also reads
     * the printer configurations stored by save_user_preset_state() (a reload only those which
     * are not loaded yet), and it never uses the preset bundle cache of debug builds. A vendor
     * template is instantiated when no usable printer configuration was made from it. The printer
     * presets of a stored configuration which have no print presets are left out, so that they
     * cannot be selected.
     */
    void load_preset_bundle(const IO::BundlePaths& paths);

    /**
     * @brief The paths of the last load_preset_bundle(), e.g. to write user presets where it reads
     * them and to load the bundle again. Empty before the first load.
     */
    const IO::BundlePaths& bundle_paths() const
    {
        return m_bundle_paths;
    }

    /**
     * @brief Preset::material_variant_root_ids() of the loaded presets, empty before the first
     * load.
     */
    std::map<std::string, std::string> material_variant_root_ids() const;

    /**
     * @brief Reads the presets stored by save_user_preset_state(), which the first project then
     * gets when it is created, before its listeners know it (e.g. the first undo snapshot): the
     * stored printer configuration and printer preset with their defaults, as a new project
     * would have them, then each stored print, tool and material preset which is available. A
     * slot whose stored preset is not available keeps its default.
     * Unsaved changes of presets are not stored, so they are not restored either.
     *
     * Call it once, after load_preset_bundle() and before the first project is created.
     */
    void read_preset_selection();

    /**
     * @brief Reports how the first project got the presets which read_preset_selection() read:
     * each slot whose stored preset is not selected, and each stored tool or material slot which
     * the printer does not have.
     *
     * Call it once, after the first project was created. Only from then on
     * save_user_preset_state() stores anything, and only what changed from then on, so that an
     * instance which changes nothing writes nothing.
     * @return What was not restored, including what the loading of the printer configurations
     * could not restore.
     */
    PresetStateRestoreReport restore_preset_selection();

    /**
     * @brief From now on, a new project starts with the presets selected last, as the desktop
     * application wants it: those of the selected config container of the active project, or of
     * the last project when it is closed, as they are saved (without unsaved changes), each one
     * as the first project gets the stored ones. Without a last selection (the first project, or
     * a printer configuration of a project only), it starts with the favorite printer which
     * @p favorite_printer gives, otherwise with the default printer. Of the printer
     * configurations which have its printer preset: the one it was made a favorite in, otherwise
     * the one used last in this session (see remember_printer_config_use()), otherwise the one of
     * the selection read at the start, otherwise the first one in the list of printer
     * configurations. Without this call, every new project starts with the default printer (the
     * command line application).
     */
    void keep_last_selection_for_new_projects(std::function<FavoritePrinter()> favorite_printer);
    /**
     * @brief As above, with all the favorite printers in their order: a new project starts with
     * the first one whose printer preset a printer configuration has, so that a favorite of a
     * deleted preset is skipped.
     */
    void keep_last_selection_for_new_projects(
        std::function<std::vector<FavoritePrinter>()> favorite_printers
    );
    /**
     * @brief The selection a new project gets, see keep_last_selection_for_new_projects(): that of
     * the selected config container of the active project. ProjectInteractor takes it before it
     * adds a new project, or before it closes the last one. None without a last selection.
     * The first project gets the one which read_preset_selection() read.
     */
    std::optional<IO::StoredPresetSelection> selection_for_new_project() const;
    /**
     * @brief Initializes the config container @p cc of a new project before it is selected:
     * with @p selection (see selection_for_new_project()), otherwise with the favorite printer
     * (see keep_last_selection_for_new_projects()), otherwise with the default printer.
     */
    void initialize_config_container_of_new_project(
        Domain::ConfigContainer& cc,
        const std::optional<IO::StoredPresetSelection>& selection
    );

    /**
     * @brief After restore_preset_selection(), stores in IO::BundlePaths::user_config_path the
     * printer configurations which changed or were made since they were last read or stored,
     * and the selected presets when they changed. Only with IO::BundlePaths::user_printer_configs.
     *
     * The file of the printer configurations is read again and only the changed configurations
     * are written into it, so that the configurations another instance stored meanwhile and the
     * entries this instance does not use stay. A configuration without a system printer preset
     * which has print presets is not stored: it would not be used after a restart. A file of a
     * newer version is never written; a damaged file is copied first.
     *
     * Reading and writing both files is done under a lock on IO::USER_PRINTER_CONFIGS_FILE_NAME
     * + ".lock" (see Utils::FileLock), so that two instances which store at the same time do not
     * lose each other's changes. When that file is a link, the file it points to is locked, read
     * and replaced; the link is assumed not to change during the save, see Utils::resolve_link().
     * When another instance holds the lock for longer than Utils::lock_budget() of @p attempt, or
     * the link cannot be followed, or the lock cannot be taken, nothing is written and the result
     * is Failed, so the next call tries again. Only when locking the open lock file reports a file
     * system without locks (see Utils::FileLock::is_unsupported()) the files are written without
     * the lock.
     *
     * A selection of presets which exist only in a project (runtime presets) is not stored, as
     * they do not exist after a restart, and neither is a selection whose printer configuration
     * is not in the file as it is now (its write failed, or another instance stored it changed).
     */
    PresetStateSaveResult
    save_user_preset_state(Utils::SaveAttempt attempt = Utils::SaveAttempt::Periodic);

    void save_user_preset(
        Domain::Preset::PresetKind kind,
        size_t slot_index
    );
    void save_user_tool_print_presets();

    /**
     * @brief Whether the selected printer, print or material preset (of @p kind, in @p slot_index
     * for a material) is a user preset stored in a file, which delete_user_preset() deletes.
     * Not a system preset, nor a preset which exists only in the project.
     */
    [[nodiscard]] bool
    can_delete_user_preset(Domain::Preset::PresetKind kind, size_t slot_index) const;
    /**
     * @brief Deletes the selected user preset of @p kind (see can_delete_user_preset()): removes
     * its file and its presets from the bundle.
     *
     * The selected config container switches, also in each other material slot with that
     * preset, to the first offered preset of: the system preset the user preset was based on;
     * for a material, the system material of the same type (the Prusament one with the shortest
     * name, otherwise the Generic one, otherwise the first one); the system preset the selected
     * presets name as default (`default_print`, `default_material`); the first system preset;
     * the first preset.
     * Unsaved changes of the deleted preset are lost, those of the other selected presets are
     * transferred to the presets selected again, as a preset switch with "Transfer" does. Every
     * other config container which uses the preset keeps it as a preset of its project (a
     * runtime preset), together with the presets selected with it.
     *
     * Nothing is deleted while another user preset inherits from the preset, while its file
     * holds another preset too or another user preset has the same id (the file and the preset
     * are removed together), when no other preset can be selected instead, or when the file
     * cannot be removed.
     *
     * The favorites of the preset are not changed here, they belong to the application: see
     * App::remove_favorites_of_deleted_preset().
     * @return The deleted preset, or an error message for the user when nothing was deleted.
     */
    tl::expected<DeletedUserPreset, std::string>
    delete_user_preset(Domain::Preset::PresetKind kind, size_t slot_index);

    /**
     * @brief Returns the slots of the selected tool print and material presets which do not
     * apply to the selected print preset with its current values, e.g. after its layer height
     * was changed. Saving the print preset without them would change the selected presets, so
     * they are saved together with it.
     */
    [[nodiscard]] IPresetDialogManager::SlotsPerKindMap presets_to_save_with_print() const;

    const PresetInteractorConfigContainerContext& config_container_context(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const;

    /**
     * @brief Load selected_preset from 3MF. This function makes sure the hw_configs and presets
     * stored there are loaded into (runtime) bundle with deduplication and all relevant IDs
     * are unique.
     * @param project_id An ID of the project
     * @param selected_preset Config container preset to load.
     * @note The ID of selected_preset's hw_config may change if it collides with already existing
     * having different values (config changed without changing its ID).
     * @return Success indication or error message bundled in `tl::expected<void, std::string>`
     */
    tl::expected<void, std::string> load_selected_preset_from_3mf(
        Domain::SelectionId project_id,
        Domain::Preset::SelectedPreset& selected_preset
    );

    const PresetInteractorConfigContainerContext& selected_config_container_context() const;

    PresetInteractorConfigContainerContext& initialize_config_container_context(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    );
    void initialize_config_container_with_default(Domain::ConfigContainer& cc);
    void initialize_config_container_with_selected(Domain::ConfigContainer& cc);

    const Domain::Preset::HwPrinterConfig& current_printer_config() const;
    const Domain::Preset::EvaluatedPrinterPreset::Preset& current_printer_preset() const;
    const Domain::Preset::SelectedPreset& selected_printer_preset() const;
    SelectedPresetIds selected_preset_ids() const;

    /**
     * @brief Returns ids of presets selected after select_printer_preset()
     * (or after select_print_preset(), when @p print_id is set). Doesn't modify any state.
     *
     * Not selected print/tool/material presets are chosen by the same rule as when their lists
     * are refilled: keep the old one (by id, or by name and origin), otherwise the default one
     * from the parent preset, otherwise the first one.
     * @param print_id  Explicitly selected print preset; chosen by the rule above when empty.
     * @param material_types  Material types preferred over the rule above.
     */
    SelectedPresetIds get_preset_ids_after_selection(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id                 = {},
        const PreferredMaterialTypes& material_types = {}
    ) const;
    /**
     * @brief Same as above, but for a hw config which isn't stored yet
     * (see evaluate_new_hw_config()).
     */
    SelectedPresetIds get_preset_ids_after_selection(
        const NewHwConfigPresets& new_presets,
        const std::string& printer_preset_id,
        const std::string& print_id                 = {},
        const PreferredMaterialTypes& material_types = {}
    ) const;

    /** @brief Printer presets evaluated for hw configs of the preset bundle. */
    const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets() const;
    /**
     * @brief Ids of the printer configurations of the preset bundle which have the printer preset
     * @p printer_preset_id, e.g. both the INDX 4T and the INDX 8T for the printer preset of the
     * CORE One INDX.
     */
    std::vector<std::string> printer_preset_config_ids(const std::string& printer_preset_id) const;
    /**
     * @brief The printer favorite which the star of @p printer, the printer configuration of a
     * printer of the printer list, stands for: the first system printer preset of that printer
     * configuration, as the first start wizard makes it a favorite, with the configuration. A
     * printer configuration which the preset bundle does not have stands for the one of the
     * bundle which selecting it selects (find_external_printer_config()).
     * @return None when no printer configuration of the bundle matches, or it has no system
     * printer preset.
     */
    std::optional<FavoritePrinter>
    printer_favorite_of(const Domain::Preset::HwPrinterConfig& printer) const;
    /** @brief Presets loaded at runtime (i.e. coming from 3MF file) of the selected project. */
    const RuntimePresets& selected_runtime_presets() const;

    PresetItemObservableList& printer_configs()
    {
        return m_printer_configs;
    }

    PresetItemObservableList& printer_presets()
    {
        return m_printer_presets;
    }

    const PresetItemObservableList& printer_presets() const
    {
        return m_printer_presets;
    }

    PresetItemObservableList& print_presets()
    {
        return m_print_presets;
    }

    const PresetItemObservableList& print_presets() const
    {
        return m_print_presets;
    }

    PresetItemCompoundObservableList& tool_presets()
    {
        return m_tool_print_presets;
    }

    const PresetItemCompoundObservableList& tool_presets() const
    {
        return m_tool_print_presets;
    }

    PresetItemCompoundObservableList& material_presets()
    {
        return m_material_presets;
    }

    const PresetItemCompoundObservableList& material_presets() const
    {
        return m_material_presets;
    }

    ToolConfigItemCompoundObservableList& tool_items()
    {
        return m_tool_items;
    }

    const ToolConfigItemCompoundObservableList& tool_items() const
    {
        return m_tool_items;
    }

    SheetConfigItemObservableList& sheet_items()
    {
        return m_sheet_items;
    }

    const SheetConfigItemObservableList& sheet_items() const
    {
        return m_sheet_items;
    }

    ObjectSettingsInteractor& object_settings_interactor() {
        return m_object_settings_interactor;
    }

    const ObjectSettingsInteractor& object_settings_interactor() const {
        return m_object_settings_interactor;
    }

    /** @param material_types  Material types preferred when material presets are selected. */
    void select_printer_config(
        const std::string& printer_hw_config_id,
        const PreferredMaterialTypes& material_types = {}
    );
    /**
     * @brief Returns id of the printer preset which select_printer_config() selects
     * for @p hw_config_id: the one with the short name of the selected printer preset,
     * otherwise the first system one.
     */
    std::string printer_preset_id_for_hw_config(const std::string& hw_config_id) const;
    /** @brief Same as above, but chosen from @p printer_presets. */
    std::string
    printer_preset_id_for_hw_config(const PrinterPresetProjectView& printer_presets) const;

    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore
     */
    void select_printer_preset(
        const std::string& printer_hw_config_id,
        const std::string& printer_preset_id,
        bool user = false
    );
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore
     */
    void select_print_preset(const std::string& id, bool user = false);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore
     */
    void select_tool_print_preset(size_t tool_index, const std::string& id, bool user = false);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore
     */
    void select_material_preset(size_t material_index, const std::string& id, bool user = false, const std::optional<std::string>& matdb_uuid = std::nullopt);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore
     */
    bool select_printer_tool_item(size_t tool_index, const std::string& id, bool user = false);
    /**
     * @param user - set this to true if action came from user (e.g. clicking a button)
     * so this would invalidate Project in a BackupStore
     */
    bool select_printer_sheet(const std::string& id, bool user = false);

    void set_material_matdb_uuid(size_t material_index, const std::string& uuid);

    using ConfigItemModifyFn = std::function<void(Domain::ConfigItem&)>;

    void set_preset_value(
        Domain::ConfigLocation location,
        int element_idx,
        const std::string& name,
        ConfigItemModifyFn modify_fn
    );

    Domain::Preset::PresetNames get_all_vendor_preset_names(
        Domain::Preset::PresetKind kind,
        const std::optional<std::string>& vendor_id = std::nullopt
    ) const override;

    virtual boost::filesystem::path selected_user_preset_path(
        Domain::Preset::PresetKind kind,
        const std::string& preset_name
    ) const override;

    void on_selected_project_changed(size_t index) override;
    void on_selected_config_container_changed(
        Domain::SelectionId project_id,
        Domain::SelectionId container_id
    ) override;

    bool validate_external_hw_config(const Domain::Preset::HwPrinterConfig&  hw_config) const;

    /**
     * @brief Find or create appropriate full hw config for given external one and select it
     * @param printer External hw config
     * @param material_types  Material types preferred when material presets are selected.
     * @return void or error message why full hw config creation failed.
     */
    tl::expected<void, std::string> select_external_printer_config(
        const Domain::Preset::HwPrinterConfig& printer,
        const PreferredMaterialTypes& material_types = {}
    );
    /**
     * @brief Returns id of an existing hw config which select_external_printer_config() selects
     * for @p printer, or std::nullopt if a new hw config would be created.
     */
    std::optional<std::string> find_external_printer_config(
        const Domain::Preset::HwPrinterConfig& printer
    ) const;
    /**
     * @brief Evaluates presets of @p hw_config, which isn't stored in the preset bundle yet,
     * i.e. what select_external_printer_config() stores for a new hw config.
     * Doesn't modify any state.
     * @return std::nullopt if select_external_printer_config() fails for @p hw_config
     *         (no printer presets, or no system one).
     */
    std::optional<NewHwConfigPresets> evaluate_new_hw_config(
        const Domain::Preset::HwPrinterConfig& hw_config
    ) const;

    /**
     * @brief Create full hw config from the preset bundle for given external one
     * @param printer External hw config
     * @return Full hw config or error message why its creation failed.
     */
    tl::expected<Domain::Preset::HwPrinterConfig, std::string> evaluate_external_printer_config(
        const Domain::Preset::HwPrinterConfig& printer
    ) const;

    /**
     * @brief Human readable summary of hw config
     * @param hw_config Hw config to describe
     * @return "Printer model / Tools / Sheet / Feeders", missing parts are skipped.
     */
    std::string ui_hw_config_summary(const Domain::Preset::HwPrinterConfig& hw_config) const;

    ConfigBoxInteractor& printer_cbi();
    PrintToolConfigBoxInteractor& print_tool_cbi();
    OverridableCBIObservableList& material_cbi_list();
    const OverridableCBIObservableList& material_cbi_list() const;

    const Domain::ConfigValue* get_override_original_value(const Domain::ConfigItem& item, size_t index = 0) const override;

    void discard_item_changes(const Domain::ConfigItem& item, size_t index = 0) override;

    void set_item_value(
        const Domain::ConfigItem& item,
        const Domain::ConfigValue& value,
        const std::vector<size_t>& indexes = {0}
    ) override;

    void set_item_override(const Domain::ConfigItem& item, bool enable, size_t index = 0) override;

    /// Replaces the macro overrides layer of the given id, or removes it when `layer` is empty.
    void set_macro_overrides(
        const std::string& id,
        std::optional<Domain::MacroOverridesLayerFDM> layer
    );

    template <typename T>
    using ConstRefBoolPair = std::pair<std::reference_wrapper<const T>, bool>;
    template <typename T>
    using ConstPtrBoolPair = std::pair<const T*, bool>;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::HwPrinterConfig>
    get_printer_config(Domain::SelectionId project_id, const std::string& hw_config_id) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::HwPrinterConfig>
    get_printer_config_unsafe(Domain::SelectionId project_id, const std::string& hw_config_id) const;
    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
    get_printer_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
    get_printer_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedPrinterPreset::Preset*
    get_printer_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    const std::string* get_printer_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;
    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset> get_print_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset> get_print_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedPrintPreset::Preset* get_print_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;
    const std::string* get_print_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
    get_tool_print_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
    get_tool_print_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedToolPrintPreset::Preset*
    get_tool_print_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;
    const std::string* get_tool_print_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
    get_material_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;
    [[nodiscard]] ConstPtrBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
    get_material_preset_unsafe(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;
    [[nodiscard]] const Domain::Preset::EvaluatedMaterialPreset::Preset*
    get_material_system_preset(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;
    const std::string* get_material_system_preset_id(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const;

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::HwPrinterConfig> get_printer_config(
        const std::string& hw_config_id
    ) const
    {
        return get_printer_config(m_selected_project_id, hw_config_id);
    }

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
    get_printer_preset(const std::string& hw_config_id, const std::string& printer_preset_id) const
    {
        return get_printer_preset(m_selected_project_id, hw_config_id, printer_preset_id);
    }

    [[nodiscard]] ConstRefBoolPair<const Domain::Preset::EvaluatedPrintPreset::Preset>
    get_print_preset(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_id
    ) const
    {
        return get_print_preset(m_selected_project_id, hw_config_id, printer_preset_id, print_id);
    }

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
    get_tool_print_preset(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index,
        const std::string& tool_print_preset_id
    ) const
    {
        return get_tool_print_preset(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            tool_index,
            tool_print_preset_id
        );
    }

    [[nodiscard]] ConstRefBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
    get_material_preset(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index,
        const std::string& material_preset_id
    ) const
    {
        return get_material_preset(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            slot_index,
            material_preset_id
        );
    }

    [[nodiscard]] HwPrinterConfigProjectView get_printer_configs_view(Domain::SelectionId project_id) const;

    [[nodiscard]] PrinterPresetProjectView
    get_printer_presets_view(Domain::SelectionId project_id, const std::string& hw_config_id) const;

    [[nodiscard]] PrintPresetProjectView get_print_presets_view(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const;

    [[nodiscard]] ToolPrintPresetProjectView get_tool_print_presets_view(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index
    ) const;

    [[nodiscard]] MaterialPresetProjectView get_material_presets_view(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index
    ) const;

    /**
     * @brief Get iterator-like view over hw printer configs.
     * @return For-range iterable of `std::pair<std::ref_wrapper<HwPrinterConfig>, bool>`
     * where the bool indicates if it is a runtime hw config.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_configs(...)) {
     *     const auto& hw_config = ref.get();
     *     // do stuff with hw_config and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_printer_configs(Domain::SelectionId project_id) const
    {
        return get_printer_configs_view(project_id).items();
    }

    /**
     * @brief Get iterator-like view over printer presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrinterPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_presets(...)) {
     *     const auto& printer_preset = ref.get();
     *     // do stuff with printer_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto
    get_printer_presets(Domain::SelectionId project_id, const std::string& hw_config_id) const
    {
        return get_printer_presets_view(project_id, hw_config_id).items();
    }

    /**
     * @brief Get iterator-like view over print presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_print_presets(...)) {
     *     const auto& print_preset = ref.get();
     *     // do stuff with print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_print_presets(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id
    ) const
    {
        return get_print_presets_view(project_id, hw_config_id, printer_preset_id).items();
    }

    /**
     * @brief Get iterator-like view over tool-print presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedToolPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_tool_print_presets(...)) {
     *     const auto& tool_print_preset = ref.get();
     *     // do stuff with tool_print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_tool_print_presets(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index
    ) const
    {
        return get_tool_print_presets_view(
                   project_id,
                   hw_config_id,
                   printer_preset_id,
                   print_preset_id,
                   tool_index
        )
            .items();
    }

    /**
     * @brief Get iterator-like view over material presets.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedMaterialPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_material_presets(...)) {
     *     const auto& material_preset = ref.get();
     *     // do stuff with material_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_material_presets(
        Domain::SelectionId project_id,
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index
    ) const
    {
        return get_material_presets_view(
                   project_id,
                   hw_config_id,
                   printer_preset_id,
                   print_preset_id,
                   slot_index
        )
            .items();
    }

    /**
     * @brief Get iterator-like view over hw printer configs for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<HwPrinterConfig>, bool>`
     * where the bool indicates if it is a runtime hw config.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_configs(...)) {
     *     const auto& hw_config = ref.get();
     *     // do stuff with hw_config and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_printer_configs() const
    {
        return get_printer_configs(m_selected_project_id);
    }

    /**
     * @brief Get iterator-like view over printer presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrinterPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_printer_presets(...)) {
     *     const auto& printer_preset = ref.get();
     *     // do stuff with printer_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_printer_presets(const std::string& hw_config_id) const
    {
        return get_printer_presets(m_selected_project_id, hw_config_id);
    }

    /**
     * @brief Get iterator-like view over print presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_print_presets(...)) {
     *     const auto& print_preset = ref.get();
     *     // do stuff with print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto
    get_print_presets(const std::string& hw_config_id, const std::string& printer_preset_id) const
    {
        return get_print_presets(m_selected_project_id, hw_config_id, printer_preset_id);
    }

    /**
     * @brief Get iterator-like view over tool-print presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedToolPrintPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_tool_print_presets(...)) {
     *     const auto& tool_print_preset = ref.get();
     *     // do stuff with tool_print_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_tool_print_presets(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t tool_index
    ) const
    {
        return get_tool_print_presets(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            tool_index
        );
    }

    /**
     * @brief Get iterator-like view over material presets for selected project.
     * @return For-range iterable of `std::pair<std::ref_wrapper<EvaluatedMaterialPreset::Preset&>, bool>`
     * where the bool indicates if it is a runtime preset.
     *
     * Intended usage
     * @code{.cpp}
     * for (const auto [ref, is_runtime] : preset_interactor.get_material_presets(...)) {
     *     const auto& material_preset = ref.get();
     *     // do stuff with material_preset and is_runtime
     * }
     * @endcode
     */
    [[nodiscard]] auto get_material_presets(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        size_t slot_index
    ) const
    {
        return get_material_presets(
            m_selected_project_id,
            hw_config_id,
            printer_preset_id,
            print_preset_id,
            slot_index
        );
    }

    bool is_tool_material_preset_selected_and_dirty(
        const std::string& hw_config_id,
        const std::string& printer_preset_id,
        const std::string& print_preset_id,
        const std::string& tool_material_preset_id,
        size_t slot_index) const;

    void discard_selected_printer_preset_changes();
    void discard_selected_print_preset_changes();
    void discard_selected_tool_print_preset_changes(size_t tool_index);
    void discard_selected_tool_material_preset_changes(size_t slot_index);

    void set_dialog_manager(IPresetDialogManager* dialog_manager) {
        m_dialog_manager = dialog_manager;
    }

    IPresetDialogManager* dialog_manager() {
        return m_dialog_manager;
    }

    void set_unsaved_changes(PresetsSwitchStates&& unsaved_changes);

    bool has_invalid_hw_config() const {
        auto& p = get_or_fail_project_context(m_selected_project_id);
        const auto& cc = m_workbench.project(m_selected_project_id).find_config_container(selected_config_container_context().config_container_id);
        return p.invalid_hw_config.has_value() && p.invalid_hw_config->id == cc->selected_preset().hw_config.id;
    }

    /**
     * @name Implementation of Biz::Preset::IPresetVisualGetter public interface
     * @{
     */
    Domain::Vec2ds system_preset_bed_shape(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    ) const override;

    Domain::Vec2ds system_preset_bed_shape(
        Domain::SelectionId project_id,
        const Domain::Preset::SelectedPreset& selected_preset
    ) const;
    /**@}*/

    bool use_hw_config_short_name() const
    {
        return m_use_hw_config_short_name;
    }

    void set_use_hw_config_short_name(bool use_short_name)
    {
        m_use_hw_config_short_name = use_short_name;
    }

    struct ToolItems {
        std::vector<Domain::Preset::HwToolConfigDef> tool_defs;
        std::vector<std::size_t> selected_tools;
    };

    [[nodiscard]] ToolItems
    get_tool_items(const Domain::Preset::HwPrinterConfig& hw_config);

    struct SheetItems {
        std::vector<Domain::Preset::HwSheetConfigDef> sheet_defs;
        std::size_t selected_sheet{};
    };

    [[nodiscard]] SheetItems
    get_sheet_items(const Domain::Preset::HwPrinterConfig& hw_config);

    /**
     * @param select_same_root_printer_preset  If true, the printer preset with the root id
     *        of the selected one is selected from @p hw_configs. Set to false, when the caller
     *        selects the printer preset itself (the unsaved changes are applied only once).
     */
    bool update_changed_printer_configs(
        const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
        bool select_same_root_printer_preset = true
    );

    tl::expected<bool, std::string> migrate_hw_config(
        Domain::Preset::HwPrinterConfig& hw_config
    );


private:
    using ProjectContexts = std::unordered_map<Domain::SelectionId, PresetInteractorProjectContext>;

    enum class ListenerType
    {
        IPresetChangedListener,
        ISlicingInputChangedListener
    };

    //using ListenerInvokeLaterBag = DeduplicatingInvokeLaterBag<ListenerType, PresetItemType, int>;
    using ListenerInvokeLaterBag = InvokeLaterBag;

    PresetInteractorConfigContainerContext& mutable_selected_config_container_context();

    Domain::Preset::SelectedPreset& mutable_selected_printer_preset();

    ProjectContexts::const_iterator get_project_context(Domain::SelectionId project_id) const
    {
        return m_project_contexts.find(project_id);
    }

    ProjectContexts::iterator get_project_context(Domain::SelectionId project_id)
    {
        return m_project_contexts.find(project_id);
    }

    const PresetInteractorProjectContext& get_or_fail_project_context(
        Domain::SelectionId project_id
    ) const
    {
        auto it = m_project_contexts.find(project_id);
        ASSERT(it != m_project_contexts.end());
        return it->second;
    }

    PresetInteractorProjectContext& get_or_fail_project_context(Domain::SelectionId project_id)
    {
        auto it = m_project_contexts.find(project_id);
        ASSERT(it != m_project_contexts.end());
        return it->second;
    }

    PresetInteractorProjectContext& get_or_create_project_context(Domain::SelectionId project_id);
    PresetInteractorConfigContainerContext& get_or_create_config_container_context(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id
    );
    tl::expected<bool, std::string> migrate_hw_config(
        const Domain::Preset::Bundle& preset_bundle,
        Domain::Preset::HwPrinterConfig& hw_config
    );
    /**
     * @brief Adds the printer configurations stored by save_user_preset_state() which are not
     * in @p preset_bundle yet. The first load reports in m_printer_configs_load_report what it
     * cannot use.
     * @return Ids of the added configurations.
     */
    std::set<std::string> load_user_printer_configs(
        Domain::Preset::Bundle& preset_bundle,
        const IO::BundlePaths& bundle_paths,
        bool first_load
    );
    /**
     * @brief The printer preset of @p stored when it can be selected, otherwise another printable
     * system printer preset of its printer configuration. Empty when there is none, or when the
     * printer configuration is not in the bundle.
     */
    std::string printer_id_to_select(const IO::StoredPresetSelection& stored) const;
    /**
     * @brief Fills @p cc as a new project with @p stored: the printer preset of
     * printer_id_to_select(), then each print, tool and material preset of @p stored which is
     * available, otherwise the default of that slot.
     * @return false, and @p cc unchanged, when printer_id_to_select() finds no printer preset.
     */
    bool fill_config_container_with_stored_selection(
        Domain::ConfigContainer& cc,
        const IO::StoredPresetSelection& stored
    );
    /**
     * @brief The printer configuration id and the printer preset id of the first favorite printer
     * of keep_last_selection_for_new_projects() which a printer configuration of the bundle has;
     * see there which configuration.
     */
    std::optional<std::pair<std::string, std::string>> favorite_printer_preset() const;
    /**
     * @brief Keeps the printer configuration of the active config container as the one used
     * last, when it is one of the bundle: a printer configuration of a project only is not there
     * for another project. Called where its printer becomes the selected one: when a printer is
     * selected, and when the printer presets are filled, as the active project or config
     * container changes (also by undo).
     */
    void remember_printer_config_use();
    using NotSelectedPresetFn = std::function<
        void(PresetStateRestoreReport::Slot slot, size_t index, const IO::StoredPresetRef& ref)>;
    /**
     * @brief Compares the selected config container, which a new project made with @p stored
     * has (see fill_config_container_with_stored_selection()), with @p stored. @p not_selected
     * gets each preset of @p stored which is not selected, and each tool or material slot which
     * the printer does not have.
     * @return Whether the printer configuration of @p stored is selected.
     */
    bool report_stored_selection(
        const IO::StoredPresetSelection& stored,
        const NotSelectedPresetFn& not_selected
    ) const;
    /**
     * @brief Remembers the printer configurations @p ids as stored with their current values, so
     * that save_user_preset_state() writes them only when they change.
     */
    void remember_stored_printer_configs(const std::set<std::string>& ids);
    /**
     * @brief Makes a copy of the damaged file @p file_name of the folder @p user_config_path,
     * unless a copy of its current content was made already.
     * @return Whether the file may be written over.
     */
    bool
    keep_copy_before_overwrite(const std::string& user_config_path, const std::string& file_name);
    /**
     * @brief The selection of the selected config container to store, nothing when it cannot be
     * restored after a restart (presets of a project).
     */
    std::optional<IO::StoredPresetSelection> selection_to_store() const;
    std::vector<Domain::Preset::EvaluatedPrinterPreset>
    evaluate_presets_for_hw_config(const Domain::Preset::HwPrinterConfig& hw_config) const;
    /**
     * @brief Common implementation of the public get_preset_ids_after_selection() overloads:
     * presets of @p hw_config are taken from @p evaluated_presets and @p runtime.
     */
    SelectedPresetIds get_preset_ids_after_selection(
        const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
        const RuntimePresets& runtime,
        const Domain::Preset::HwPrinterConfig& hw_config,
        const std::string& printer_preset_id,
        const std::string& print_id,
        const PreferredMaterialTypes& material_types
    ) const;
    /**
     * @brief Updates presets for changed hw configuration
     * @return Returns true if the updated presets are valid, otherwise false---the caller is then
     * responsible to revert changes to changed hw_config of selected config container.
     */
    bool update_changed_selected_preset_hw_config(Domain::Preset::HwPrinterConfig& hw_config);

    /**
     * @brief Returns hw configuration which changes of selected config container start from:
     * the pending invalid one (if it belongs to the selected printer), otherwise the selected one.
     */
    Domain::Preset::HwPrinterConfig hw_config_to_change(Domain::SelectionId project_id) const;

    const std::string& selected_hw_config_id() const;

    /**
     * @brief Saves the selected preset of @p kind as @p new_name. If it cannot be saved, the
     * preset stays as it was, and the function returns false after telling the user. If not
     * @p report_errors, it throws instead, unless the data could not be written to the opened file
     * (Yaml::WriteError).
     */
    bool save_user_preset_internal(
        Domain::Preset::PresetKind kind,
        size_t slot_index,
        const KeySet& item_names_to_omit,
        std::string new_name,
        InvokeLaterBag& bag,
        bool report_errors = true
    );
    /**
     * @brief Returns the values of the other presets which the conditions of the selected preset
     * of @p kind refer to, as it was evaluated and as it is evaluated after the presets being
     * saved now are saved.
     */
    [[nodiscard]] IO::OtherPresetValues
    other_preset_values_for_saving(Domain::Preset::PresetKind kind) const;
    void update_vendor_presets(std::mutex& mut, Domain::Preset::Bundle& preset_bundle, const std::string& vendor_id);
    void reload_vendor_presets(const std::string& vendor_id);
    /**
     * @brief Points all config box interactors of @p selected_preset to the current original
     * presets.
     * @note reload_vendor_presets() re-creates the evaluated presets, so the original config
     * boxes cached in the interactors are dangling afterwards.
     */
    void refresh_original_config_boxes(Domain::Preset::SelectedPreset& selected_preset);

    void fill_config_container_with_selected_preset(
        Domain::ConfigContainer& cc,
        const std::string& printer_hw_config_id,
        const std::string& printer_preset_id,
        bool printer_only,
        ListenerInvokeLaterBag& bag
    );

    void select_printer_config_internal(
        const std::string& printer_hw_config_id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        const PreferredMaterialTypes& material_types = {}
    );
    void select_printer_preset_internal(
        const std::string& printer_hw_config_id,
        const std::string printer_preset_id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        const PreferredMaterialTypes& material_types = {}
    );
    void select_print_preset_internal(
        const std::string id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void select_tool_print_preset_internal(
        size_t tool_index,
        const std::string id,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void select_material_preset_internal(
        size_t material_index,
        const std::string id,
        bool no_data_update,
        const std::optional<std::string>& matdb_uuid,
        ListenerInvokeLaterBag& bag
    );

    bool print_has_unsaved_changes() const;
    bool tool_print_has_unsaved_changes(size_t tool_index) const;
    bool material_has_unsaved_changes(size_t tool_index) const;

    /**
     * @brief Fills the printer config items. The printer config is selected again only if
     * the selected hw config or its printer preset doesn't exist anymore.
     * @return true if the selection was changed and propagated.
     */
    bool fill_printer_configs(bool no_data_update, ListenerInvokeLaterBag& bag);
    void fill_printer_presets(bool no_data_update, ListenerInvokeLaterBag& bag);
    void fill_print_presets(
        const Domain::Preset::SelectedPreset& selected_preset,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void fill_tools_presets(
        const Domain::Preset::SelectedPreset& selected_preset,
        bool no_data_update,
        ListenerInvokeLaterBag& bag
    );
    void fill_materials_presets(
        Domain::Preset::SelectedPreset& selected_preset,
        bool no_data_update,
        ListenerInvokeLaterBag& bag,
        const PreferredMaterialTypes& material_types = {}
    );
    void fill_tool_items(const Domain::Preset::HwPrinterConfig& hw_config);

    void fill_sheet_items(const Domain::Preset::HwPrinterConfig& hw_config);

    void fill_selected_material_cbis(
        Domain::Preset::SelectedPreset& selected_preset,
        bool force_fill_originals=false
    );
    void update_print_tool_cbi(
        Domain::Preset::SelectedPreset& selected_preset,
        Domain::SelectionId config_container_id
    );

    /** @brief Returns count of config containers (in all projects) using hw config @p hw_config_id. */
    size_t hw_config_use_count(const std::string& hw_config_id) const;
    bool duplicate_hw_config_if_needed_and_update(Domain::Preset::HwPrinterConfig& hw_config, ListenerInvokeLaterBag& bag);
    /**
     * @brief Same as update_changed_printer_configs(), but listeners and other deferred work
     * run with @p bag, i.e. at the end of the caller's operation.
     * @note If the selected hw config is changed in place and @p select_same_root_printer_preset
     * is false, the caller has to select the printer config itself to apply the changes.
     */
    bool update_changed_printer_configs_internal(
        const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
        bool select_same_root_printer_preset,
        ListenerInvokeLaterBag& bag
    );

    void invoke_slicing_input_changed();
    void invoke_on_preset_value_changed(const Domain::ConfigItem& config_item);
    PresetsSwitchStates::iterator find_unsaved_change(
        PresetDiffOperation operation,
        Domain::Preset::PresetKind kind,
        std::optional<size_t> tool_id = std::nullopt);
    void
    process_all_save_changes(Domain::Preset::SelectedPreset& selected_preset, InvokeLaterBag& bag);
    void process_operation_from_unsaved_changes(
        Domain::Preset::SelectedPreset& selected_preset,
        PresetDiffOperation operation,
        ListenerInvokeLaterBag& bag,
        std::optional<Domain::Preset::PresetKind> kind = std::nullopt,
        std::optional<size_t> tool_id                  = std::nullopt
    );

    /**
     * @brief Removes the evaluated preset @p preset_id of @p kind from the bundle. Each config
     * container which uses it keeps it as a runtime preset of its project, see
     * keep_deleted_preset_in_project().
     */
    void delete_preset(Domain::Preset::PresetKind kind, const std::string& preset_ids);
    /**
     * @brief Copies the preset @p preset_id of @p kind which @p selected_preset of the project
     * @p project_id uses, and the presets selected with it which are evaluated for it (the
     * print, tool print and material presets of a printer preset; the tool print and material
     * presets of a print preset), into the runtime presets of the project, before the preset is
     * removed from the bundle.
     */
    void keep_deleted_preset_in_project(
        Domain::SelectionId project_id,
        Domain::Preset::SelectedPreset& selected_preset,
        Domain::Preset::PresetKind kind,
        const std::string& preset_id
    );
    /**
     * @brief The node of the user preset file of the selected preset of @p kind in
     * @p slot_index (see can_delete_user_preset()), none when there is no such file.
     */
    const Domain::Preset::RootPresetNode*
    find_selected_user_preset_node(Domain::Preset::PresetKind kind, size_t slot_index) const;

    void set_from_original_value(const Domain::ConfigItem& item, size_t index = 0);

    bool change_hw_config_and_validate(Domain::SelectionId project_id, const std::function<void(Domain::Preset::HwPrinterConfig&)>& modifier);

private:
    using SetAccessorMap = std::map<const OverridableConfigBoxInteractor*, OverridableConfigBoxInteractor::SetAccessor>;

    Domain::Workbench& m_workbench;
    Scene::SceneInteractor& m_scene_interactor;
    Slicing::SlicingInteractor& m_slicing_interactor;
    BackupStore& m_backup_store;
    IO::BundlePaths m_bundle_paths;

    PresetItemObservableList m_printer_configs;
    PresetItemObservableList m_printer_presets;
    PresetItemObservableList m_print_presets;
    PresetItemCompoundObservableList::WriteAccessor m_tool_print_presets_writer;
    PresetItemCompoundObservableList m_tool_print_presets{m_tool_print_presets_writer};
    PresetItemCompoundObservableList::WriteAccessor m_material_presets_writer;
    PresetItemCompoundObservableList m_material_presets{m_material_presets_writer};
    ToolConfigItemCompoundObservableList::WriteAccessor m_tool_items_writer;
    ToolConfigItemCompoundObservableList m_tool_items{m_tool_items_writer};
    SheetConfigItemObservableList m_sheet_items;

    ObjectSettingsInteractor::SetAccessor m_object_settings_interactor_accessor;
    ObjectSettingsInteractor m_object_settings_interactor;

    ProjectContexts m_project_contexts;

    ConfigBoxInteractor::SetAccessor m_printer_cbi_accessor;
    ConfigBoxInteractor m_printer_cbi;
    PrintToolConfigBoxInteractor::SetAccessor m_print_tool_cbi_accessor;
    PrintToolConfigBoxInteractor m_print_tool_cbi;
    OverridableCBIObservableList m_material_cbi_list;
    SetAccessorMap m_material_accessors; ///< Contains All SetAccessors currently in use

    Domain::SelectionId m_selected_project_id{Domain::INVALID_ID};

    IPresetDialogManager* m_dialog_manager{ nullptr };
    PresetsSwitchStates m_unsaved_changes;
    SelectedPresetIds m_unsaved_changes_selected_ids;

    /**
     * @brief The preset lists to refresh after saving presets. Presets saved together (e.g. a
     * print preset with its tool print presets) share one deferred refresh, which starts with
     * the list of the topmost saved kind (printer, print, tool print, material), as refreshing a
     * list refreshes the lists below it.
     */
    struct SavedPresetsRefresh
    {
        Domain::Preset::PresetKind kind;
        // The saved preset of this kind was a runtime preset, the saved one has to be selected.
        bool reselect_saved;
        // A print preset was saved: the tool print and material presets saved with it apply to
        // it as saved.
        bool print_saved{false};
    };

    std::optional<SavedPresetsRefresh> m_saved_presets_refresh;

    bool m_use_hw_config_short_name{true};

    /** @brief What the first load_preset_bundle() could not restore. */
    PresetStateRestoreReport m_printer_configs_load_report;
    /** @brief Ids of the configurations load_preset_bundle() read from the file. */
    std::set<std::string> m_loaded_config_ids;
    /**
     * @brief The JSON of the printer configurations as this instance last read or stored them
     * (IO::printer_config_json()); a configuration which is not here is not stored yet.
     */
    std::map<std::string, std::string> m_stored_config_json;
    /**
     * @brief The entry of each printer configuration in the file as this instance last read or
     * wrote it (IO::stored_printer_config_json()), to see whether another instance changed it.
     */
    std::map<std::string, std::string> m_config_json_on_disk;

    struct DamagedFileCopy
    {
        /** @brief File name of the copy. */
        std::string name;
        /** @brief The content which was copied. */
        std::string content;
    };

    /** @brief The copy of each damaged file (by its file name) not written over since. */
    std::map<std::string, DamagedFileCopy> m_damaged_file_copies;
    /** @brief The selection as restored or last stored. */
    std::optional<IO::StoredPresetSelection> m_stored_selection;
    /** @brief The selection read by read_preset_selection(). */
    std::optional<IO::StoredPresetSelection> m_selection_at_start;
    /** @brief The error of read_preset_selection(), empty without one. */
    std::string m_selection_read_error;
    /** @brief Set by keep_last_selection_for_new_projects(). */
    std::optional<std::function<std::vector<FavoritePrinter>()>> m_favorite_printers;
    /**
     * @brief Printer configurations of the bundle used in this session (see
     * remember_printer_config_use()), each with the number of its last use: a higher one was used
     * later.
     */
    std::map<std::string, std::uint64_t> m_printer_config_uses;
    /** @brief The number of the last use in m_printer_config_uses. */
    std::uint64_t m_last_printer_config_use{0};
    bool m_preset_state_restored{false};
    /** @brief Last error of save_user_preset_state() per file, logged once. */
    std::map<std::string, std::string> m_save_errors;
};
} // namespace Slic3r::Biz::Preset
