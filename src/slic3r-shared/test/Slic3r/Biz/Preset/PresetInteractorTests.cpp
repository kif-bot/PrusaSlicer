#include <algorithm>
#include <cerrno>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>

#include <chrono>
#include <thread>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedRenameFailure.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/App/AppSettingsAdvanced.hpp"
#include "Slic3r/App/DeleteUserPreset.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/NameValidator.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"

namespace fs = boost::filesystem;


template <typename T>
void update_diff(
    Slic3r::Biz::Preset::PresetsSwitchStates& ret,
    Slic3r::Biz::Preset::PresetDiffOperation operation,
    std::optional<std::string> new_name,
    const T& original,
    const T& selected,
    const std::function<const Slic3r::Domain::ConfigBox&(const T&)>& getter,
    Slic3r::Domain::Preset::PresetKind kind,
    std::optional<size_t> slot = std::nullopt
)
{
    auto diff = getter(selected).diff_keys(getter(original));
    for (const auto& key : diff) {
        Slic3r::Biz::Preset::PresetSwitchState dest{
            .operation       = operation,
            .new_preset_name = new_name
        };
        const auto it = getter(selected).find(key);
        if (it.is_override) {
            dest.overrides.insert({key, it.item->value()});
        } else {
            dest.items.insert({key, it.item->value()});
        }
        ret.emplace(Slic3r::Biz::Preset::PresetSwitchKindId{kind, slot}, std::move(dest));
    }
}

class TestPresetDialogManager : public Slic3r::Biz::Preset::IPresetDialogManager
{
public:
    PresetsSwitchStates show_unsaved_changes_dialog(
        const std::string& dialog_name,
        const Slic3r::Domain::ConfigPack& config_original,
        const Slic3r::Domain::ConfigPack& config_selected,
        Slic3r::Domain::ConfigPack* config_new_selected,
        const Slic3r::Biz::Preset::PresetSelectionNames& preset_names,
        const Slic3r::Biz::Preset::PresetSelectionNames& preset_names_new,
        const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
        bool new_printer_has_multiple_extruders = false
    ) override
    {
        ++unsaved_changes_dialog_calls;
        PresetsSwitchStates ret;
        std::visit(
            Slic3r::Domain::overloaded{
                [&](const Slic3r::Domain::ConfigPackFDM& original)
                {
                    const auto& selected = std::get<Slic3r::Domain::ConfigPackFDM>(config_selected);
                    update_diff<Slic3r::Domain::ConfigPackFDM>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox& { return p.printer; },
                        Slic3r::Domain::Preset::PresetKind::FdmPrinter
                    );
                    update_diff<Slic3r::Domain::ConfigPackFDM>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox& { return p.print; },
                        Slic3r::Domain::Preset::PresetKind::FdmPrint
                    );
                    for (size_t i = 0; i < original.tool.size(); i++) {
                        update_diff<Slic3r::Domain::ConfigPackFDM>(
                            ret,
                            operation,
                            new_name,
                            original,
                            selected,
                            [&](const auto& p) -> const Slic3r::Domain::ConfigBox&
                            { return p.tool[i]; },
                            Slic3r::Domain::Preset::PresetKind::FdmToolPrint, i
                        );
                        update_diff<Slic3r::Domain::ConfigPackFDM>(
                            ret,
                            operation,
                            new_name,
                            original,
                            selected,
                            [&](const auto& p) -> const Slic3r::Domain::ConfigBox&
                            { return p.filament[i]; },
                            Slic3r::Domain::Preset::PresetKind::FdmMaterial, i
                        );
                    }
                },
                [&](const Slic3r::Domain::ConfigPackSLA& original)
                {
                    const auto& selected = std::get<Slic3r::Domain::ConfigPackSLA>(config_selected);
                    update_diff<Slic3r::Domain::ConfigPackSLA>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox&
                        { return p.sla_printer_settings; },
                        Slic3r::Domain::Preset::PresetKind::SlaPrinter
                    );
                    update_diff<Slic3r::Domain::ConfigPackSLA>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox&
                        { return p.sla_print_settings; },
                        Slic3r::Domain::Preset::PresetKind::SlaPrint
                    );
                    update_diff<Slic3r::Domain::ConfigPackSLA>(
                        ret,
                        operation,
                        new_name,
                        original,
                        selected,
                        [](const auto& p) -> const Slic3r::Domain::ConfigBox&
                        { return p.sla_material_settings; },
                        Slic3r::Domain::Preset::PresetKind::SlaMaterial
                    );
                }
            },
            config_original
        );
        return ret;
    }

    std::string show_save_dialog(
        Slic3r::Domain::Preset::PresetKind kind,
        const std::string& original_name,
        const Slic3r::Biz::Preset::PresetInteractor& preset_interactor
    ) override
    {
        return new_name;
    }

    NamesPerKindMap show_save_print_tool_dialog(
        const NamesPerKindMap& original_names_per_kind,
        const SlotsPerKindMap& slots_saved_with_print,
        const Slic3r::Biz::Preset::PresetInteractor& preset_interactor
    ) override
    {
        ++save_print_tool_dialog_calls;
        listed_print_tool_names       = original_names_per_kind;
        listed_slots_saved_with_print = slots_saved_with_print;
        if (print_tool_names_provider)
            return print_tool_names_provider(original_names_per_kind, slots_saved_with_print);
        return new_print_tool_names;
    }

    void show_save_error(const std::string& message) override
    {
        save_errors.push_back(message);
    }

    Slic3r::Biz::Preset::PresetDiffOperation operation = Slic3r::Biz::Preset::PresetDiffOperation::Save;
    std::vector<std::string> save_errors;
    size_t unsaved_changes_dialog_calls{0};
    std::string new_name{"test"};
    NamesPerKindMap new_print_tool_names = {
        {Slic3r::Domain::Preset::PresetKind::FdmPrint, {"print_test"}},
        {Slic3r::Domain::Preset::PresetKind::FdmToolPrint, {"tool1_test", "tool2_test"}}
    };
    // Returns the names instead of new_print_tool_names if set.
    std::function<NamesPerKindMap(const NamesPerKindMap&, const SlotsPerKindMap&)>
        print_tool_names_provider;
    size_t save_print_tool_dialog_calls{0};
    NamesPerKindMap listed_print_tool_names;
    SlotsPerKindMap listed_slots_saved_with_print;
};



struct BaseProjectInteractorFixture
{
    Slic3r::Domain::Workbench workbench;
    Slic3r::App::Platform::StdMainThreadDispatcher main_thread_dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{main_thread_dispatcher};
    Tests::JobManagerScope job_manager_scope{main_thread_dispatcher};
    Slic3r::Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Biz::ProjectInteractor project_interactor{workbench, main_thread_dispatcher, thumbnail_image_generator};
    TestPresetDialogManager preset_dialog_manager;

    BaseProjectInteractorFixture()
    {
        project_interactor.preset_interactor().set_dialog_manager(&preset_dialog_manager);
    }

    virtual ~BaseProjectInteractorFixture()
    {
        main_thread_dispatcher.close();
    }
};

struct LoadedProjectInteractorFixture : BaseProjectInteractorFixture
{
    const Slic3r::Biz::Preset::IO::BundlePaths bundle_paths{
        Slic3r::Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
    };

    LoadedProjectInteractorFixture()
    {
        auto& preset_interactor = project_interactor.preset_interactor();
        preset_interactor.set_use_hw_config_short_name(false);
        preset_interactor.load_preset_bundle(bundle_paths);
    }

    ~LoadedProjectInteractorFixture() override
    {
        fs::remove_all(bundle_paths.user_bundle_path);
    }
};

template <typename T>
const T* find_if(const Slic3r::Biz::IObservableList<T>& list, const std::function<bool(const T&)>& predicate)
{
    for (size_t i = 0, n = list.size(); i < n; ++i) {
        if (predicate(list.at(i)))
            return &list.at(i);
    }
    return nullptr;
}

template <typename T>
const T* find_by_name(const Slic3r::Biz::IObservableList<T>& list, const std::string& name)
{
    return find_if<T>(list, [&](const T& item) { return item.name == name; });
}


TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Preset Interactor Tests", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto& printer_items = preset_interactor.printer_configs();
    REQUIRE(printer_items.items().size() > 0);

    auto switch_printer_and_verify = [&](const std::string& printer_name)     {
        std::optional<size_t> printer_idx;
        for (size_t i = 0, n = printer_items.items().size(); i < n; ++i) {
            const auto& item = printer_items.items().at(i);
            if (item.hw_printer_config_name == printer_name) {
                printer_idx = i;
                break;
            }
        }
        REQUIRE(printer_idx.has_value() == true);
        const auto& selected_printer = printer_items.items().at(printer_idx.value());
        preset_interactor.select_printer_config(selected_printer.hw_printer_config_id);

        const auto selected_printer_idx = printer_items.selected_index();
        REQUIRE(selected_printer_idx != Slic3r::Domain::INVALID_ID);
        REQUIRE(printer_items.items().at(selected_printer_idx).hw_printer_config_name == printer_name);
    };

    auto switch_print_and_verify = [&](const std::string& print_name) -> const auto&
    {
        const auto& p_ptr = find_by_name(preset_interactor.print_presets().items(), print_name);
        REQUIRE(p_ptr != nullptr);
        const auto& p = *p_ptr;
        REQUIRE(p.id.empty() == false);
        preset_interactor.select_print_preset(p.id);
        const auto& selected_idx = preset_interactor.print_presets().selected_index();
        REQUIRE(preset_interactor.print_presets().items().at(selected_idx).name == print_name);
        return p.id;
    };


    // Validate precondition: selected printer
    {
        const auto selected_printer_idx = printer_items.selected_index();
        REQUIRE(selected_printer_idx != Slic3r::Domain::INVALID_ID);
        REQUIRE(printer_items.items().at(selected_printer_idx).hw_printer_config_name.starts_with("Prusa CORE One"));
    }

    // Make sure the printer is switched to Prusa CORE One 0.4 HF
    switch_printer_and_verify("Prusa CORE One 0.4 HF");

    // Switch print to 0.20mm
    switch_print_and_verify("0.20mm");

    // Switch printer to Prusa CORE One 0.6 HF
    switch_printer_and_verify("Prusa CORE One 0.6 HF");

    // Verify that printer preset stays 0.20mm
    {
        const auto& print_presets = preset_interactor.print_presets();
        const auto print_preset_idx = print_presets.selected_index();
        REQUIRE(print_presets.items().at(print_preset_idx).name == "0.20mm");
    }

    {
        const auto user_preset_name = preset_dialog_manager.new_name;

        auto user_preset = find_if<Slic3r::Biz::Preset::PresetItem>(
            preset_interactor.print_presets().items(),
            [&](const auto& p) -> bool { return p.name == user_preset_name; }
        );
        REQUIRE(user_preset == nullptr);

        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(2.0); }
        );
        const auto* p20 = find_by_name(preset_interactor.print_presets().items(), "0.20mm");
        REQUIRE(p20 != nullptr);

        bool can_select = Slic3r::Biz::Preset::PresetSelectionCheck::can_select_print_preset(
            preset_interactor,
            p20->id
        );
        REQUIRE(can_select);
        const auto& hw_config = preset_interactor.current_printer_config();
        preset_interactor.select_print_preset(p20->id);
        fs::path saved_preset_path = Slic3r::Biz::Preset::IO::preset_path(
            bundle_paths,
            Slic3r::Domain::Preset::PresetKind::FdmPrint,
            preset_dialog_manager.new_name,
            hw_config.vendor_id,
            hw_config.repo_id
        );
        REQUIRE(fs::exists(saved_preset_path));

        user_preset = find_if<Slic3r::Biz::Preset::PresetItem>(
            preset_interactor.print_presets().items(),
            [&](const auto& p) -> bool { return p.name == user_preset_name; }
        );
        REQUIRE(user_preset != nullptr);

        preset_interactor.load_preset_bundle(bundle_paths);
        switch_printer_and_verify("Prusa CORE One 0.6 HF");
        user_preset = find_if<Slic3r::Biz::Preset::PresetItem>(
            preset_interactor.print_presets().items(),
            [&](const auto& p) -> bool { return p.name == user_preset_name; }
        );
        INFO(preset_interactor.current_printer_config().name);
        REQUIRE(user_preset != nullptr);
    }
}


namespace {

/**
 * @brief Selects the printer configuration @p name of the printer configurations of
 * @p preset_interactor.
 */
void select_printer_config_by_name(
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    const std::string& name
)
{
    const auto* config = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [&name](const auto& item) { return item.hw_printer_config_name == name; }
    );
    REQUIRE(config != nullptr);
    preset_interactor.select_printer_config(config->hw_printer_config_id);
    REQUIRE(preset_interactor.current_printer_config().name == name);
}

/** @brief A copy of the material item @p name of the first slot. */
Slic3r::Biz::Preset::PresetItem material_item(
    const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    const std::string& name
)
{
    const auto* item = find_by_name(preset_interactor.material_presets().at(0).items(), name);
    REQUIRE(item != nullptr);
    return *item;
}

} // namespace

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A favorite material stays a favorite when the nozzle changes",
    "[PresetInteractor][preset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    select_printer_config_by_name(preset_interactor, "Prusa CORE One 0.4 HF");
    const Slic3r::Biz::Preset::PresetItem nozzle_04 =
        material_item(preset_interactor, "Prusament PLA");

    // What the star of the material selection dialog does.
    Slic3r::App::AppSettingsAdvanced settings;
    settings.toggle_material_favorite_preset(nozzle_04.root_id);

    select_printer_config_by_name(preset_interactor, "Prusa CORE One 0.6 HF");
    const Slic3r::Biz::Preset::PresetItem nozzle_06 =
        material_item(preset_interactor, "Prusament PLA");

    // Two variants of one preset, Prusament PLA @COREONE HF0.4 and HF0.6.
    REQUIRE(nozzle_06.id != nozzle_04.id);
    CHECK(nozzle_06.root_id == nozzle_04.root_id);
    CHECK(settings.contains_material_favorite_preset(nozzle_06.root_id));
    // Stored as the preset itself, not as the variant for the nozzle it was starred with.
    CHECK(settings.material_favorite_presets == std::set<std::string>{"Prusament PLA"});
}

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A favorite material of an earlier version is stored by its root id",
    "[PresetInteractor][preset]"
)
{
    const std::map<std::string, std::string> root_ids =
        project_interactor.preset_interactor().material_variant_root_ids();
    // Prusament PLA @COREONE 0.4 and its high flow variant, Prusament PLA @COREONE HF0.4.
    CHECK(root_ids.at("SrLL/Kb3S3O12Ml5heVQng") == "Prusament PLA");
    CHECK(root_ids.at("8au3ClJGTQ27ArVbVNVF6Q") == "Prusament PLA");
    CHECK_FALSE(root_ids.contains("Prusament PLA"));

    Slic3r::App::AppSettingsAdvanced settings;
    settings.material_favorite_presets = {"8au3ClJGTQ27ArVbVNVF6Q", "not a known preset"};
    settings.use_root_ids_for_material_favorites(root_ids);
    CHECK(
        settings.material_favorite_presets
        == std::set<std::string>{"Prusament PLA", "not a known preset"}
    );
}

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A favorite user material stays a favorite after the presets are loaded again",
    "[PresetInteractor][preset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor        = project_interactor.preset_interactor();
    preset_dialog_manager.new_name = "test material";
    select_printer_config_by_name(preset_interactor, "Prusa CORE One 0.4 HF");

    const Slic3r::Biz::Preset::PresetItem prusament =
        material_item(preset_interactor, "Prusament PLA");
    preset_interactor.select_material_preset(0, prusament.id);
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        0,
        "filament_notes",
        [](Slic3r::Domain::ConfigItem& item) { item.set(std::string{"user preset"}); }
    );
    preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmMaterial, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());

    const Slic3r::Biz::Preset::PresetItem user = material_item(preset_interactor, "test material");
    REQUIRE(user.origin == Slic3r::Domain::Preset::PresetOrigin::User);
    REQUIRE(!user.root_id.empty());
    CHECK(user.root_id != prusament.root_id);

    Slic3r::App::AppSettingsAdvanced settings;
    settings.toggle_material_favorite_preset(user.root_id);

    preset_interactor.load_preset_bundle(bundle_paths);
    settings.use_root_ids_for_material_favorites(preset_interactor.material_variant_root_ids());
    select_printer_config_by_name(preset_interactor, "Prusa CORE One 0.4 HF");
    const Slic3r::Biz::Preset::PresetItem reloaded =
        material_item(preset_interactor, "test material");
    CHECK(reloaded.root_id == user.root_id);
    CHECK(settings.contains_material_favorite_preset(reloaded.root_id));
}


namespace {

/** @brief Whether @p node or one of its variants, at any depth, has the id @p id. */
bool has_node_id(const Slic3r::Domain::Preset::PresetNode& node, const std::string& id)
{
    return node.id == id
        || std::ranges::any_of(
               node.variants,
               [&id](const Slic3r::Domain::Preset::PresetNode& variant)
               { return has_node_id(variant, id); }
        );
}

} // namespace

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A favorite user material of an earlier version is stored by its root id",
    "[PresetInteractor][preset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor        = project_interactor.preset_interactor();
    preset_dialog_manager.new_name = "test material";
    select_printer_config_by_name(preset_interactor, "Prusa CORE One 0.4 HF");
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        0,
        "filament_notes",
        [](Slic3r::Domain::ConfigItem& item) { item.set(std::string{"user preset"}); }
    );
    preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmMaterial, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    const Slic3r::Biz::Preset::PresetItem user = material_item(preset_interactor, "test material");
    REQUIRE(user.origin == Slic3r::Domain::Preset::PresetOrigin::User);

    // The saved file, as loaded: the root of the user preset is not the variant the item is.
    const Slic3r::Domain::Preset::RootPresetNode* saved_root = nullptr;
    for (const auto& vendor_bundle : workbench.preset_bundle().vendor_bundles | std::views::values)
    {
        const auto materials =
            vendor_bundle.presets.find(Slic3r::Domain::Preset::PresetKind::FdmMaterial);
        if (materials == vendor_bundle.presets.end()) {
            continue;
        }
        for (const auto& root : materials->second) {
            if (root.origin == Slic3r::Domain::Preset::PresetOrigin::User
                && has_node_id(root, user.id))
            {
                saved_root = &root;
            }
        }
    }
    REQUIRE(saved_root != nullptr);
    REQUIRE(!saved_root->id.empty());
    REQUIRE(saved_root->id != user.id);

    // An earlier version starred the item by its id.
    Slic3r::App::AppSettingsAdvanced settings;
    settings.toggle_material_favorite_preset(user.id);
    settings.use_root_ids_for_material_favorites(preset_interactor.material_variant_root_ids());
    CHECK(settings.material_favorite_presets == std::set<std::string>{saved_root->id});
    CHECK(user.root_id == saved_root->id);
    CHECK(settings.contains_material_favorite_preset(user.root_id));
}

TEST_CASE("A material preset without a root id keeps the favorites of its variants", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    PresetNode nested;
    nested.id = "nested";
    PresetNode variant;
    variant.id = "variant";
    variant.variants.push_back(nested);
    RootPresetNode with_id;
    with_id.kind = PresetKind::FdmMaterial;
    with_id.id   = "root";
    with_id.variants.push_back(variant);

    // The id of a preset is optional.
    PresetNode unnamed_variant;
    unnamed_variant.id = "variant of a root without an id";
    RootPresetNode without_id;
    without_id.kind = PresetKind::FdmMaterial;
    without_id.variants.push_back(unnamed_variant);

    VendorBundles vendor_bundles;
    vendor_bundles["vendor"].presets[PresetKind::FdmMaterial] = {with_id, without_id};
    const std::map<std::string, std::string> root_ids =
        Slic3r::Biz::Preset::material_variant_root_ids(vendor_bundles);
    CHECK(root_ids == std::map<std::string, std::string>{{"nested", "root"}, {"variant", "root"}});

    Slic3r::App::AppSettingsAdvanced settings;
    settings.material_favorite_presets = {"nested", "variant of a root without an id"};
    settings.use_root_ids_for_material_favorites(root_ids);
    CHECK(
        settings.material_favorite_presets
        == std::set<std::string>{"root", "variant of a root without an id"}
    );
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Unsaved SLA material changes are not lost when switching material", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Discard;

    const auto& printer_items = preset_interactor.printer_configs().items();
    const Slic3r::Biz::Preset::PresetItem* sla_printer = nullptr;
    for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
        const auto& item = printer_items.at(i);
        const auto& hw_config = workbench.preset_bundle().printer_configs.at(item.hw_printer_config_id);
        if (hw_config.technology == Slic3r::Domain::PrinterTechnology::SLA) {
            sla_printer = &item;
            break;
        }
    }
    REQUIRE(sla_printer != nullptr);
    preset_interactor.select_printer_config(sla_printer->hw_printer_config_id);
    REQUIRE(preset_interactor.selected_printer_preset().technology() == Slic3r::Domain::PrinterTechnology::SLA);

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.materials.size() == 1);
    const std::string selected_material_id = selected_preset.materials.front().id;

    std::string other_material_id;
    const auto& material_items = preset_interactor.material_presets().at(0).items();
    for (size_t i = 0, n = material_items.size(); i < n; ++i) {
        if (material_items.at(i).id != selected_material_id) {
            other_material_id = material_items.at(i).id;
            break;
        }
    }
    REQUIRE(!other_material_id.empty());

    // Without modifications, switching the material does not need to ask anything.
    REQUIRE(Slic3r::Biz::Preset::PresetSelectionCheck::can_select_material_preset(
        preset_interactor, 0, other_material_id
    ));
    REQUIRE(preset_dialog_manager.unsaved_changes_dialog_calls == 0);

    const double exposure_time = std::get<Slic3r::Domain::SLAMaterialSettings>(
        selected_preset.materials.front().values
    ).items.opt("exposure_time").get<double>();
    preset_interactor.set_preset_value(
        Slic3r::Domain::SLAConfigLocation::Material,
        0,
        "exposure_time",
        [exposure_time](auto& item) { item.set(exposure_time + 1.0); }
    );

    // The modified material must be offered to the user instead of being silently dropped.
    REQUIRE(Slic3r::Biz::Preset::PresetSelectionCheck::can_select_material_preset(
        preset_interactor, 0, other_material_id
    ));
    CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
}

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A full preset selection discards leftover transferred unsaved changes",
    "[PresetInteractor][preset][UnsavedChangesTransfer]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto brim_width   = [](const Slic3r::Domain::Preset::SelectedPreset& preset)
    {
        return std::get<Slic3r::Domain::PrintSettings>(preset.print.values)
            .items.opt("brim_width")
            .get<double>();
    };

    const auto& selected_preset = preset_interactor.selected_printer_preset();
    const double transferred    = brim_width(selected_preset) + 2.0;
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [transferred](auto& item) { item.set(transferred); }
    );

    std::string other_print_id;
    const auto& print_items = preset_interactor.print_presets().items();
    for (size_t i = 0, n = print_items.size(); i < n; ++i) {
        if (print_items.at(i).id != selected_preset.print.id) {
            other_print_id = print_items.at(i).id;
            break;
        }
    }
    REQUIRE(!other_print_id.empty());

    // The full selection of a new project without unsaved changes.
    Slic3r::Domain::ConfigContainer reference;
    preset_interactor.initialize_config_container_with_default(reference);

    // The user transfers the modified print settings in the unsaved changes dialog. The matching
    // selection of the print preset is skipped on purpose: the transferred state left behind is
    // the case under test.
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Transfer;
    REQUIRE(
        Slic3r::Biz::Preset::PresetSelectionCheck::
            can_select_print_preset(preset_interactor, other_print_id)
    );
    REQUIRE(preset_dialog_manager.unsaved_changes_dialog_calls == 1);

    // A full selection of all presets, as of a 3MF with geometry only, starts from clean presets:
    // it returns without the transferred settings, which belong to another selection.
    Slic3r::Domain::ConfigContainer config_container;
    preset_interactor.initialize_config_container_with_default(config_container);
    CHECK(brim_width(config_container.selected_preset()) != transferred);
    CHECK(
        brim_width(config_container.selected_preset()) == brim_width(reference.selected_preset())
    );

    // A leftover state is not applied by a later selection either.
    preset_interactor.select_print_preset(other_print_id);
    const auto& selected = preset_interactor.selected_printer_preset();
    const auto& other_print =
        preset_interactor
            .get_print_preset(selected.hw_config.id, selected.printer.id, other_print_id)
            .first.get();
    CHECK(
        brim_width(selected)
        == std::get<Slic3r::Domain::PrintSettings>(other_print.values)
               .items.opt("brim_width")
               .get<double>()
    );
}

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A new project discards leftover transferred unsaved changes",
    "[PresetInteractor][preset][UnsavedChangesTransfer]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto brim_width   = [](const Slic3r::Domain::Preset::SelectedPreset& preset)
    {
        return std::get<Slic3r::Domain::PrintSettings>(preset.print.values)
            .items.opt("brim_width")
            .get<double>();
    };
    const double original = brim_width(preset_interactor.selected_printer_preset());

    const double transferred = original + 2.0;
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [transferred](auto& item) { item.set(transferred); }
    );

    std::string other_print_id;
    {
        const auto& selected_preset = preset_interactor.selected_printer_preset();
        const auto& print_items     = preset_interactor.print_presets().items();
        for (size_t i = 0, n = print_items.size(); i < n; ++i) {
            if (print_items.at(i).id != selected_preset.print.id) {
                other_print_id = print_items.at(i).id;
                break;
            }
        }
    }
    REQUIRE(!other_print_id.empty());

    // The user transfers the modified print settings in the unsaved changes dialog, but no
    // selection follows, as after a failed switch or save of a physical printer.
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Transfer;
    REQUIRE(
        Slic3r::Biz::Preset::PresetSelectionCheck::
            can_select_print_preset(preset_interactor, other_print_id)
    );
    REQUIRE(preset_dialog_manager.unsaved_changes_dialog_calls == 1);

    // The new project starts from clean presets.
    project_interactor.new_project();
    const auto& selected = preset_interactor.selected_printer_preset();
    CHECK(brim_width(selected) == original);

    // No state is left behind: selecting another print preset of the new project gets its own
    // values.
    const auto& print_items = preset_interactor.print_presets().items();
    std::string next_print_id;
    for (size_t i = 0, n = print_items.size(); i < n; ++i) {
        if (print_items.at(i).id != selected.print.id) {
            next_print_id = print_items.at(i).id;
            break;
        }
    }
    REQUIRE(!next_print_id.empty());
    preset_interactor.select_print_preset(next_print_id);
    const auto& next_print =
        preset_interactor
            .get_print_preset(selected.hw_config.id, selected.printer.id, next_print_id)
            .first.get();
    CHECK(
        brim_width(preset_interactor.selected_printer_preset())
        == std::get<Slic3r::Domain::PrintSettings>(next_print.values)
               .items.opt("brim_width")
               .get<double>()
    );
    CHECK(preset_dialog_manager.unsaved_changes_dialog_calls == 1);
}

TEST_CASE_METHOD(LoadedProjectInteractorFixture, "Switching to an SLA printer clears the sheet selection", "[PresetInteractor][preset]")
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    // The default printer is an FFF one with print sheets.
    REQUIRE(preset_interactor.selected_printer_preset().technology() == Slic3r::Domain::PrinterTechnology::FFF);
    REQUIRE(preset_interactor.sheet_items().items().size() > 0);
    REQUIRE(preset_interactor.sheet_items().selected_index() != Slic3r::Domain::INVALID_ID);

    const auto& printer_items = preset_interactor.printer_configs().items();
    const Slic3r::Biz::Preset::PresetItem* sla_printer = nullptr;
    for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
        const auto& item = printer_items.at(i);
        const auto& hw_config = workbench.preset_bundle().printer_configs.at(item.hw_printer_config_id);
        if (hw_config.technology == Slic3r::Domain::PrinterTechnology::SLA) {
            sla_printer = &item;
            break;
        }
    }
    REQUIRE(sla_printer != nullptr);
    preset_interactor.select_printer_config(sla_printer->hw_printer_config_id);

    // SLA printers have no sheets, so nothing may stay selected (a view created now reads it).
    CHECK(preset_interactor.sheet_items().items().size() == 0);
    CHECK(preset_interactor.sheet_items().selected_index() == Slic3r::Domain::INVALID_ID);
}

struct MultiToolProjectInteractorFixture : BaseProjectInteractorFixture
{
    // A bundle with the presets of the multi tool printers.
    const Slic3r::Biz::Preset::IO::BundlePaths bundle_paths{
        Slic3r::Biz::Preset::IO::BundlePaths::
            make_test_runtime(Tests::get_datadir() / "hw_config_connect")
    };

    MultiToolProjectInteractorFixture()
    {
        auto& preset_interactor = project_interactor.preset_interactor();
        preset_interactor.set_use_hw_config_short_name(false);
        preset_interactor.load_preset_bundle(bundle_paths);
    }

    ~MultiToolProjectInteractorFixture() override
    {
        fs::remove_all(bundle_paths.user_bundle_path);
    }
};

TEST_CASE_METHOD(
    MultiToolProjectInteractorFixture,
    "A full preset selection with fewer slots discards leftover transferred unsaved changes",
    "[PresetInteractor][preset][UnsavedChangesTransfer]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto brim_width   = [](const Slic3r::Domain::Preset::SelectedPreset& preset)
    {
        return std::get<Slic3r::Domain::PrintSettings>(preset.print.values)
            .items.opt("brim_width")
            .get<double>();
    };

    // The full selection of a new project without unsaved changes.
    Slic3r::Domain::ConfigContainer reference;
    preset_interactor.initialize_config_container_with_default(reference);
    const size_t reference_tools     = reference.selected_preset().tools.size();
    const size_t reference_materials = reference.selected_preset().materials.size();

    // The printer with the most tools, more than the printer of a new project has.
    const Slic3r::Biz::Preset::PresetItem* printer = nullptr;
    size_t tool_count                              = 0;
    const auto& printer_items                      = preset_interactor.printer_configs().items();
    for (size_t i = 0, n = printer_items.size(); i < n; ++i) {
        const auto& item = printer_items.at(i);
        const auto& hw_config =
            workbench.preset_bundle().printer_configs.at(item.hw_printer_config_id);
        if (hw_config.technology == Slic3r::Domain::PrinterTechnology::FFF
            && hw_config.tool_count > tool_count)
        {
            printer    = &item;
            tool_count = hw_config.tool_count;
        }
    }
    REQUIRE(printer != nullptr);
    INFO(printer->hw_printer_config_name);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);
    const auto& selected_preset = preset_interactor.selected_printer_preset();
    REQUIRE(selected_preset.tools.size() == tool_count);
    REQUIRE(selected_preset.materials.size() >= tool_count);
    REQUIRE(tool_count > reference_tools);
    REQUIRE(tool_count > reference_materials);
    const size_t last = tool_count - 1;

    // Modifications of the print and of the last tool and material slot.
    const double transferred = brim_width(selected_preset) + 2.0;
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [transferred](auto& item) { item.set(transferred); }
    );
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        static_cast<int>(last),
        "filament_colour",
        [](Slic3r::Domain::ConfigItem& item) { item.set(std::string{"#123456"}); }
    );
    const auto* perimeter_speed =
        selected_preset.tools.at(last).config_box().find("perimeter_speed").item;
    REQUIRE(perimeter_speed != nullptr);
    preset_interactor.set_item_override(*perimeter_speed, true, last);
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Tool,
        static_cast<int>(last),
        "perimeter_speed",
        [](auto& item) { item.set(23.); }
    );

    std::string other_print_id;
    const auto& print_items = preset_interactor.print_presets().items();
    for (size_t i = 0, n = print_items.size(); i < n; ++i) {
        if (print_items.at(i).id != selected_preset.print.id) {
            other_print_id = print_items.at(i).id;
            break;
        }
    }
    REQUIRE(!other_print_id.empty());

    // The user transfers all modifications in the unsaved changes dialog. The matching selection
    // of the print preset is skipped on purpose: the transferred states left behind are the case
    // under test.
    preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Transfer;
    REQUIRE(
        Slic3r::Biz::Preset::PresetSelectionCheck::
            can_select_print_preset(preset_interactor, other_print_id)
    );
    REQUIRE(preset_dialog_manager.unsaved_changes_dialog_calls == 1);

    // The full selection of a new project has fewer slots: it keeps its slots and discards the
    // leftover states, the print settings included.
    Slic3r::Domain::ConfigContainer config_container;
    preset_interactor.initialize_config_container_with_default(config_container);
    CHECK(config_container.selected_preset().tools.size() == reference_tools);
    CHECK(config_container.selected_preset().materials.size() == reference_materials);
    CHECK(
        brim_width(config_container.selected_preset()) == brim_width(reference.selected_preset())
    );
}

TEST_CASE_METHOD(
    MultiToolProjectInteractorFixture,
    "Print and tool print presets can be saved with a custom layer height",
    "[PresetInteractor][preset]"
)
{
    using Slic3r::Domain::Preset::PresetKind;

    // The tool print presets of these printers apply to selected layer heights only.
    const std::string printer_name = GENERATE(
        std::string{"Prusa XL 0.4"},
        std::string{"Prusa XL 2T "},
        std::string{"Prusa CORE One INDX 4T "}
    );
    INFO(printer_name);

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [&printer_name](const auto& item) { return item.name.starts_with(printer_name); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);
    const size_t tool_count = preset_interactor.selected_printer_preset().tools.size();

    std::vector<std::string> tool_names;
    for (size_t i = 0; i < tool_count; ++i) {
        tool_names.push_back("tool" + std::to_string(i + 1) + "_test");
    }
    preset_dialog_manager.new_name             = "print_test";
    preset_dialog_manager.new_print_tool_names = {
        {PresetKind::FdmPrint, {"print_test"}},
        {PresetKind::FdmToolPrint, tool_names},
    };

    double layer_height{};
    bool has_tool_print_presets{};
    SECTION("layer height with tool print presets")
    {
        layer_height           = 0.15;
        has_tool_print_presets = true;
    }
    SECTION("layer height without tool print presets")
    {
        layer_height           = 0.17;
        has_tool_print_presets = false;
    }
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "layer_height",
        [layer_height](auto& item) { item.set(layer_height); }
    );
    // The tool print presets of no layer height apply, they are saved with the print preset.
    if (!has_tool_print_presets)
        CHECK(preset_interactor.presets_to_save_with_print().contains(PresetKind::FdmToolPrint));
    preset_interactor.save_user_tool_print_presets();

    const auto names = preset_interactor.get_all_vendor_preset_names(PresetKind::FdmPrint);
    CHECK(std::ranges::any_of(names, [](const auto& name) { return name.name == "print_test"; }));

    // Saving does not change the selected presets, the saved print preset stays selected.
    const auto& selected_preset = preset_interactor.selected_printer_preset();
    const double selected_layer_height =
        std::get<Slic3r::Domain::PrintSettings>(selected_preset.print.values)
            .items.opt("layer_height")
            .get<double>();
    CHECK(selected_preset.print.name == "print_test");
    CHECK(selected_layer_height == layer_height);
    // The print preset selector shows the selected print preset.
    const auto& print_presets = preset_interactor.print_presets();
    REQUIRE(print_presets.selected_index() < print_presets.items().size());
    CHECK(print_presets.items().at(print_presets.selected_index()).id == selected_preset.print.id);
    bool saved_print_listed{false};
    for (size_t i = 0; i < print_presets.items().size(); ++i) {
        saved_print_listed = saved_print_listed || print_presets.items().at(i).name == "print_test";
    }
    CHECK(saved_print_listed);
    REQUIRE(selected_preset.tools.size() == tool_count);
    REQUIRE(preset_interactor.tool_presets().size() == tool_count);
    for (size_t i = 0; i < tool_count; ++i) {
        CHECK(preset_interactor.tool_presets().at(i).items().size() > 0);
    }
}

namespace {

struct BundledProfilesInteractorFixture : BaseProjectInteractorFixture
{
    // The profile bundles shipped with the application.
    const Slic3r::Biz::Preset::IO::BundlePaths bundle_paths{
        Slic3r::Biz::Preset::IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})
    };

    BundledProfilesInteractorFixture()
    {
        auto& preset_interactor = project_interactor.preset_interactor();
        preset_interactor.set_use_hw_config_short_name(false);
        preset_interactor.load_preset_bundle(bundle_paths);
    }

    ~BundledProfilesInteractorFixture() override
    {
        fs::remove_all(bundle_paths.user_bundle_path);
    }
};

/**
 * @brief What the user sees: the selected presets and their values.
 */
struct SelectedState
{
    std::string printer_id;
    std::string print_id;
    std::string print_name;
    std::vector<std::string> tool_ids;
    std::vector<std::string> tool_names;
    std::vector<std::string> material_ids;
    std::vector<std::string> material_names;
    Slic3r::Domain::Preset::SelectedPreset preset;

    explicit SelectedState(const Slic3r::Domain::Preset::SelectedPreset& selected) :
        printer_id(selected.printer.id),
        print_id(selected.print.id),
        print_name(selected.print.name),
        preset(selected)
    {
        for (const auto& tool : selected.tools) {
            tool_ids.push_back(tool.id);
            tool_names.push_back(tool.name);
        }
        for (const auto& material : selected.materials) {
            material_ids.push_back(material.id);
            material_names.push_back(material.name);
        }
    }
};

std::vector<std::string>
diff_keys(const Slic3r::Domain::ConfigBox& lhs, const Slic3r::Domain::ConfigBox& rhs)
{
    auto keys = lhs.diff_keys(rhs);
    std::ranges::sort(keys);
    return keys;
}

double print_layer_height(const Slic3r::Domain::Preset::SelectedPreset& preset)
{
    const auto* item = preset.print.config_box().items.find("layer_height");
    REQUIRE(item != nullptr);
    return item->value().get<double>();
}

void set_print_layer_height(
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    double layer_height
)
{
    const bool fff = preset_interactor.selected_printer_preset().technology()
        == Slic3r::Domain::PrinterTechnology::FFF;
    preset_interactor.set_preset_value(
        fff ? Slic3r::Domain::ConfigLocation{Slic3r::Domain::FDMConfigLocation::Print} :
              Slic3r::Domain::ConfigLocation{Slic3r::Domain::SLAConfigLocation::Print},
        0,
        "layer_height",
        [layer_height](auto& item) { item.set(layer_height); }
    );
}

} // namespace

// The invariant of fork issue #459: saving presets does not change what the user sees, i.e. after
// saving, the evaluated presets give the same selected presets and the same values as before.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "Saving a print preset does not change the selected presets of any bundled printer",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    using Slic3r::Domain::Preset::PresetKind;
    using NamesPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap;
    using SlotsPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::SlotsPerKindMap;

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();

    std::vector<std::pair<std::string, std::string>> printer_configs;
    for (size_t i = 0, n = preset_interactor.printer_configs().items().size(); i < n; ++i) {
        const auto& item = preset_interactor.printer_configs().items().at(i);
        printer_configs.emplace_back(item.hw_printer_config_id, item.name);
    }
    REQUIRE(printer_configs.size() > 10);

    size_t saves{0};
    size_t saves_with_dependent_presets{0};
    for (const auto& [hw_config_id, printer_name] : printer_configs) {
        preset_interactor.select_printer_config(hw_config_id);
        const auto& selected = preset_interactor.selected_printer_preset();
        const bool fff       = selected.technology() == Slic3r::Domain::PrinterTechnology::FFF;

        // The layer heights of the vendor print presets, to which presets with conditions on the
        // layer height apply, and layer heights which no vendor preset has.
        std::set<double> layer_heights;
        for (const auto& [print, is_runtime] :
             preset_interactor.get_print_presets(selected.hw_config.id, selected.printer.id))
        {
            const auto* item = print.get().config_box().items.find("layer_height");
            if (item != nullptr)
                layer_heights.insert(item->value().get<double>());
        }
        REQUIRE(!layer_heights.empty());
        std::vector<double> cases{*layer_heights.begin(), *layer_heights.rbegin()};
        if (fff) {
            // The last one needs 17 significant digits to be read back exactly.
            cases.insert(cases.end(), {0.17, 0.123456789, 0.12345678901234501});
        } else {
            cases.insert(cases.end(), {0.04, 0.0123456789});
        }

        for (const double layer_height : cases) {
            ++saves;
            const std::string suffix = std::to_string(saves);
            INFO(printer_name << ", layer height " << layer_height);

            set_print_layer_height(preset_interactor, layer_height);
            const SelectedState before{preset_interactor.selected_printer_preset()};
            const SlotsPerKindMap saved_with_print = preset_interactor.presets_to_save_with_print();

            // The user saves only the print preset and what the dialog requires.
            preset_dialog_manager.new_name = "print " + suffix;
            preset_dialog_manager.print_tool_names_provider =
                [&suffix](const NamesPerKindMap& original, const SlotsPerKindMap& required)
            {
                NamesPerKindMap names;
                for (const auto& [kind, original_names] : original) {
                    auto& kind_names = names[kind];
                    for (size_t slot = 0; slot < original_names.size(); ++slot) {
                        const auto required_it = required.find(kind);
                        const bool save        = Slic3r::Domain::Preset::is_print(kind)
                            || (required_it != required.end()
                                && std::ranges::find(required_it->second, slot)
                                    != required_it->second.end());
                        if (Slic3r::Domain::Preset::is_print(kind))
                            kind_names.push_back("print " + suffix);
                        else
                            kind_names.push_back(
                                save ? fmt::format("{} {} {}", int(kind), slot, suffix) : ""
                            );
                    }
                }
                return names;
            };
            const size_t dialog_calls = preset_dialog_manager.save_print_tool_dialog_calls;
            preset_interactor.save_user_tool_print_presets();
            if (!saved_with_print.empty()) {
                ++saves_with_dependent_presets;
                CHECK(preset_dialog_manager.save_print_tool_dialog_calls == dialog_calls + 1);
                CHECK(preset_dialog_manager.listed_slots_saved_with_print == saved_with_print);
            }

            const SelectedState after{preset_interactor.selected_printer_preset()};
            // The presets as evaluated from the saved files.
            const std::string& hw_id = after.preset.hw_config.id;
            const auto& evaluated_print =
                preset_interactor.get_print_preset(hw_id, after.printer_id, after.print_id)
                    .first.get();
            CHECK(
                diff_keys(evaluated_print.config_box(), before.preset.print.config_box()).empty()
            );
            CHECK(after.printer_id == before.printer_id);
            // The saved print preset is selected, with the values the user saw.
            CHECK(after.print_id != before.print_id);
            CHECK(Slic3r::Domain::Preset::short_name(after.print_name) == "print " + suffix);
            CHECK(print_layer_height(after.preset) == layer_height);
            CHECK(
                diff_keys(after.preset.print.config_box(), before.preset.print.config_box()).empty()
            );
            CHECK(diff_keys(after.preset.printer.config_box(), before.preset.printer.config_box())
                      .empty());

            const auto check_dependent =
                [&](PresetKind kind,
                    const std::vector<std::string>& ids_before,
                    const std::vector<std::string>& ids_after,
                    const std::vector<std::string>& names_after,
                    const auto& presets_before,
                    const auto& presets_after,
                    const auto& evaluated)
            {
                REQUIRE(ids_after.size() == ids_before.size());
                const auto required_it = saved_with_print.find(kind);
                for (size_t slot = 0; slot < ids_before.size(); ++slot) {
                    INFO("kind " << int(kind) << ", slot " << slot);
                    const bool saved = required_it != saved_with_print.end()
                        && std::ranges::find(required_it->second, slot)
                            != required_it->second.end();
                    if (saved) {
                        CHECK(
                            std::string{Slic3r::Domain::Preset::short_name(names_after[slot])}
                            == fmt::format("{} {} {}", int(kind), slot, suffix)
                        );
                    } else {
                        CHECK(ids_after[slot] == ids_before[slot]);
                    }
                    const auto keys = diff_keys(
                        presets_after[slot].config_box(),
                        presets_before[slot].config_box()
                    );
                    for (const auto& key : keys) {
                        const auto value = [&key](const Slic3r::Domain::ConfigBox& box)
                        {
                            const auto found        = box.find(key);
                            const std::string state = found.is_override ?
                                (box.overrides.get(key).has_value() ?
                                     "override on " :
                                     "override off ") :
                                "item ";
                            return state
                                + found.item->visit(
                                    []<typename T>(const T& v) -> std::string
                                    {
                                        if constexpr (std::is_same_v<T, double>)
                                            return fmt::format("{}", v);
                                        else
                                            return "?";
                                    }
                                );
                        };
                        UNSCOPED_INFO(
                            key
                            << ": "
                            << value(presets_before[slot].config_box())
                            << " -> "
                            << value(presets_after[slot].config_box())
                        );
                    }
                    CHECK(keys.empty());
                    CHECK(diff_keys(
                              evaluated(slot, ids_after[slot]).config_box(),
                              presets_before[slot].config_box()
                    )
                              .empty());
                }
            };
            check_dependent(
                Slic3r::Domain::Preset::tool_print_kind(selected.technology()),
                before.tool_ids,
                after.tool_ids,
                after.tool_names,
                before.preset.tools,
                after.preset.tools,
                [&](size_t slot, const std::string& id) -> const auto&
                {
                    return preset_interactor
                        .get_tool_print_preset(hw_id, after.printer_id, after.print_id, slot, id)
                        .first.get();
                }
            );
            check_dependent(
                Slic3r::Domain::Preset::material_kind(selected.technology()),
                before.material_ids,
                after.material_ids,
                after.material_names,
                before.preset.materials,
                after.preset.materials,
                [&](size_t slot, const std::string& id) -> const auto&
                {
                    return preset_interactor
                        .get_material_preset(hw_id, after.printer_id, after.print_id, slot, id)
                        .first.get();
                }
            );
        }
    }
    // Both kinds of cases ran: with and without presets which depend on the print preset.
    CHECK(saves_with_dependent_presets > 0);
    CHECK(saves_with_dependent_presets < saves);
}

TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "Saving a print preset keeps the print presets saved before",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    using Slic3r::Domain::Preset::PresetKind;
    using NamesPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap;
    using SlotsPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::SlotsPerKindMap;

    // Saving the second print preset replaces the tool print presets saved with the first one,
    // or saves new ones.
    const bool replace_tool_presets = GENERATE(false, true);
    INFO("replace tool print presets " << replace_tool_presets);

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.starts_with("Prusa CORE One INDX 4T"); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);

    // Saves the print preset, and the tool print presets it requires with the given names.
    auto save = [&](const std::string& print_name, const std::string& tool_name)
    {
        preset_dialog_manager.new_name = print_name;
        preset_dialog_manager.print_tool_names_provider =
            [&](const NamesPerKindMap& original, const SlotsPerKindMap& required)
        {
            NamesPerKindMap names;
            for (const auto& [kind, original_names] : original) {
                for (size_t slot = 0; slot < original_names.size(); ++slot) {
                    const bool is_required = required.contains(kind)
                        && std::ranges::find(required.at(kind), slot) != required.at(kind).end();
                    names[kind].push_back(
                        Slic3r::Domain::Preset::is_print(kind) ? print_name :
                            is_required ? fmt::format("{} {}", tool_name, slot) :
                                          std::string{}
                    );
                }
            }
            return names;
        };
        preset_interactor.save_user_tool_print_presets();
    };

    // No system tool print preset applies to these layer heights.
    set_print_layer_height(preset_interactor, 0.17);
    save("print A", "tool A");
    const SelectedState saved_a{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(saved_a.print_name) == "print A");
    REQUIRE(saved_a.tool_names.size() == 4);

    set_print_layer_height(preset_interactor, 0.13);
    save("print B", replace_tool_presets ? "tool A" : "tool B");
    const SelectedState saved_b{preset_interactor.selected_printer_preset()};
    CHECK(Slic3r::Domain::Preset::short_name(saved_b.print_name) == "print B");
    CHECK(print_layer_height(saved_b.preset) == 0.13);

    // The first print preset is still offered, with the tool print presets saved with it. (They
    // are equal, and selecting a print preset selects the first one which applies in each slot.)
    const std::string& hw_id = saved_b.preset.hw_config.id;
    std::optional<std::string> print_a_id;
    for (const auto& [print, is_runtime] :
         preset_interactor.get_print_presets(hw_id, saved_b.printer_id))
    {
        if (Slic3r::Domain::Preset::short_name(print.get().name) == "print A")
            print_a_id = print.get().id;
    }
    REQUIRE(print_a_id.has_value());
    preset_interactor.select_print_preset(*print_a_id, true);
    const SelectedState selected_a{preset_interactor.selected_printer_preset()};
    CHECK(print_layer_height(selected_a.preset) == 0.17);
    CHECK(
        diff_keys(selected_a.preset.print.config_box(), saved_a.preset.print.config_box()).empty()
    );
    REQUIRE(selected_a.tool_names.size() == saved_a.tool_names.size());
    for (size_t slot = 0; slot < saved_a.tool_names.size(); ++slot) {
        INFO("tool " << slot);
        CHECK(
            std::string{Slic3r::Domain::Preset::short_name(selected_a.tool_names[slot])}
                .starts_with("tool A ")
        );
        CHECK(diff_keys(
                  selected_a.preset.tools[slot].config_box(),
                  saved_a.preset.tools[slot].config_box()
        )
                  .empty());
    }
}

namespace {

/**
 * @brief Returns the names the save dialog suggests for the print preset saved as @p print_name
 * and for the presets saved with it, and no name for the other presets, which are not saved.
 */
Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap suggested_names(
    const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    const Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap& original,
    const Slic3r::Biz::Preset::IPresetDialogManager::SlotsPerKindMap& required,
    const std::string& print_name
)
{
    Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap names;
    for (const auto& [kind, original_names] : original) {
        std::vector<std::string> names_taken;
        for (size_t slot = 0; slot < original_names.size(); ++slot) {
            const bool is_required = required.contains(kind)
                && std::ranges::find(required.at(kind), slot) != required.at(kind).end();
            if (Slic3r::Domain::Preset::is_print(kind)) {
                names[kind].push_back(print_name);
            } else if (is_required) {
                const Slic3r::Biz::Preset::NameValidator
                    validator{preset_interactor, kind, original_names[slot], false};
                names_taken.push_back(validator.unused_name(
                    fmt::format("{} - Copy", original_names[slot]),
                    false,
                    names_taken
                ));
                names[kind].push_back(names_taken.back());
            } else {
                names[kind].emplace_back();
            }
        }
    }
    return names;
}

std::optional<std::string> find_print_preset_id(
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    const std::string& print_name
)
{
    const auto& selected = preset_interactor.selected_printer_preset();
    for (const auto& [print, is_runtime] :
         preset_interactor.get_print_presets(selected.hw_config.id, selected.printer.id))
    {
        if (Slic3r::Domain::Preset::short_name(print.get().name) == print_name)
            return print.get().id;
    }
    return std::nullopt;
}

std::optional<double> tool_perimeter_speed(const Slic3r::Domain::Preset::SelectedPreset& preset)
{
    const auto item = preset.tools.at(0).config_box().overrides.get("perimeter_speed");
    if (!item.has_value())
        return std::nullopt;
    return item->value().get<double>();
}

} // namespace

TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "Print presets saved from the same print preset keep their own tool print presets",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    using Slic3r::Domain::Preset::PresetKind;
    using NamesPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap;
    using SlotsPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::SlotsPerKindMap;

    // The tool print presets of print preset C are saved with the names the dialog suggests, or
    // the user chooses the names of the ones of print preset B, to replace them.
    const bool replace_b = GENERATE(false, true);
    INFO("replace the tool print presets of print preset B " << replace_b);

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.starts_with("Prusa CORE One INDX 4T"); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);

    NamesPerKindMap saved_names;
    auto save =
        [&](const std::string& print_name,
            const std::optional<NamesPerKindMap>& names = std::nullopt)
    {
        preset_dialog_manager.print_tool_names_provider =
            [&](const NamesPerKindMap& original, const SlotsPerKindMap& required)
        {
            saved_names =
                names ? *names : suggested_names(preset_interactor, original, required, print_name);
            return saved_names;
        };
        preset_interactor.save_user_tool_print_presets();
    };

    // No system tool print preset applies to these layer heights.
    set_print_layer_height(preset_interactor, 0.17);
    save("print A");
    const SelectedState saved_a{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(saved_a.print_name) == "print A");

    set_print_layer_height(preset_interactor, 0.13);
    save("print B");
    const SelectedState saved_b{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(saved_b.print_name) == "print B");
    const NamesPerKindMap names_b = saved_names;
    REQUIRE(names_b.contains(PresetKind::FdmToolPrint));

    // Back to print preset A, a tool prints its perimeters slower in print preset C.
    const auto print_a_id = find_print_preset_id(preset_interactor, "print A");
    REQUIRE(print_a_id.has_value());
    preset_interactor.select_print_preset(*print_a_id, true);
    // Selecting a print preset selects the first tool print preset which applies in each slot:
    // the ones saved with print preset A are equal.
    const auto is_subset =
        [](const std::vector<std::string>& ids, const std::vector<std::string>& of)
    {
        return std::ranges::
            all_of(ids, [&of](const auto& id) { return std::ranges::find(of, id) != of.end(); });
    };
    REQUIRE(is_subset(
        SelectedState{preset_interactor.selected_printer_preset()}.tool_ids,
        saved_a.tool_ids
    ));
    const auto* perimeter_speed =
        preset_interactor.selected_printer_preset()
            .tools.at(0)
            .config_box()
            .find("perimeter_speed")
            .item;
    REQUIRE(perimeter_speed != nullptr);
    preset_interactor.set_item_override(*perimeter_speed, true, 0);
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Tool,
        0,
        "perimeter_speed",
        [](auto& item) { item.set(23.); }
    );
    set_print_layer_height(preset_interactor, 0.18);
    if (replace_b) {
        NamesPerKindMap names_c          = names_b;
        names_c.at(PresetKind::FdmPrint) = {"print C"};
        save("print C", names_c);
    } else {
        save("print C");
    }
    const SelectedState saved_c{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(saved_c.print_name) == "print C");
    CHECK(print_layer_height(saved_c.preset) == 0.18);
    CHECK(tool_perimeter_speed(saved_c.preset) == 23.);
    if (!replace_b) {
        // The dialog suggests names of no saved preset.
        for (const auto& name : saved_names.at(PresetKind::FdmToolPrint)) {
            INFO(name);
            CHECK(
                std::ranges::find(names_b.at(PresetKind::FdmToolPrint), name)
                == names_b.at(PresetKind::FdmToolPrint).end()
            );
        }
    }

    // Every tool print preset file keeps an identity of its own.
    std::set<std::string> tool_root_ids;
    std::set<std::string> tool_ids;
    size_t tool_root_id_count{0};
    size_t tool_id_count{0};
    for (const auto& name : preset_interactor.get_all_vendor_preset_names(PresetKind::FdmToolPrint))
    {
        if (name.origin != Slic3r::Domain::Preset::PresetOrigin::User)
            continue;
        tool_root_ids.insert(name.root_id.begin(), name.root_id.end());
        tool_root_id_count += name.root_id.size();
        tool_ids.insert(name.id.begin(), name.id.end());
        tool_id_count += name.id.size();
    }
    CHECK(tool_root_ids.size() == tool_root_id_count);
    CHECK(tool_ids.size() == tool_id_count);
    // The tool print presets saved with print preset A keep their identities.
    for (const auto& id : saved_a.tool_ids)
        CHECK(tool_ids.contains(id));
    for (size_t slot = 0; slot < saved_c.tool_ids.size(); ++slot) {
        INFO("tool " << slot);
        CHECK(
            std::ranges::find(saved_a.tool_ids, saved_c.tool_ids[slot]) == saved_a.tool_ids.end()
        );
    }

    // Print preset A is offered with its tool print presets as they were.
    preset_interactor.select_print_preset(*print_a_id, true);
    const SelectedState selected_a{preset_interactor.selected_printer_preset()};
    CHECK(is_subset(selected_a.tool_ids, saved_a.tool_ids));
    CHECK(print_layer_height(selected_a.preset) == 0.17);
    CHECK(tool_perimeter_speed(selected_a.preset) == tool_perimeter_speed(saved_a.preset));

    // Print preset B is offered with its tool print presets as they were, unless the user chose
    // to replace them.
    const auto print_b_id = find_print_preset_id(preset_interactor, "print B");
    REQUIRE(print_b_id.has_value());
    preset_interactor.select_print_preset(*print_b_id, true);
    const SelectedState selected_b{preset_interactor.selected_printer_preset()};
    CHECK(print_layer_height(selected_b.preset) == 0.13);
    if (!replace_b) {
        CHECK(is_subset(selected_b.tool_ids, saved_b.tool_ids));
        CHECK(tool_perimeter_speed(selected_b.preset) == tool_perimeter_speed(saved_b.preset));
    }
}

TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A preset which cannot be saved stays as it was",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.starts_with("Prusa XL 0.4"); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);
    const auto print_kind = Slic3r::Domain::Preset::PresetKind::FdmPrint;
    const auto save       = [&]
    {
        preset_dialog_manager.new_name = "print A";
        preset_dialog_manager.print_tool_names_provider =
            [&](const auto& original, const auto& required)
        { return suggested_names(preset_interactor, original, required, "print A"); };
        preset_interactor.save_user_tool_print_presets();
    };

    set_print_layer_height(preset_interactor, 0.17);
    save();
    const SelectedState saved{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(saved.print_name) == "print A");
    const auto path = preset_interactor.selected_user_preset_path(print_kind, "print A");
    REQUIRE(fs::exists(path));
    const auto read_file = [](const fs::path& file)
    {
        std::ifstream stream{file.string(), std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{stream}, {}};
    };
    const std::string saved_file = read_file(path);

    // The preset directory cannot be written, so replacing the saved preset fails: it is the case
    // also when the disk is full, see the test of writing files.
    const fs::path preset_dir  = path.parent_path();
    const auto dir_permissions = fs::status(preset_dir).permissions();
    fs::permissions(preset_dir, fs::owner_read | fs::owner_exe);

    struct RestorePermissions
    {
        fs::path dir;
        fs::perms perms;

        ~RestorePermissions()
        {
            fs::permissions(dir, perms);
        }
    } restore_permissions{preset_dir, dir_permissions};

    {
        // E.g. running as root, the directory stays writable.
        std::ofstream probe{(preset_dir / "probe").string()};
        if (probe.is_open()) {
            probe.close();
            fs::remove(preset_dir / "probe");
            SKIP("The preset directory cannot be made read-only");
        }
    }
    const auto files_in_dir = [&preset_dir]
    {
        std::set<std::string> files;
        for (const auto& entry : fs::directory_iterator{preset_dir})
            files.insert(entry.path().filename().string());
        return files;
    };
    const std::set<std::string> saved_files = files_in_dir();
    set_print_layer_height(preset_interactor, 0.13);

    SECTION("saving the print settings")
    {
        save();

        CHECK(preset_dialog_manager.save_errors.size() == 1);
        CHECK(read_file(path) == saved_file);
        CHECK(files_in_dir() == saved_files);
        const SelectedState selected{preset_interactor.selected_printer_preset()};
        CHECK(selected.print_id == saved.print_id);
        CHECK(selected.print_name == saved.print_name);
        // The changes are kept, so that they can be saved again.
        CHECK(print_layer_height(selected.preset) == 0.13);

        fs::permissions(preset_dir, dir_permissions);
        save();
        CHECK(preset_dialog_manager.save_errors.size() == 1);
        CHECK(read_file(path) != saved_file);
        // No file written aside is left.
        for (const auto& file : files_in_dir())
            CHECK(!file.ends_with(".saving"));
        const auto print_a_id = find_print_preset_id(preset_interactor, "print A");
        REQUIRE(print_a_id.has_value());
        CHECK(*print_a_id == saved.print_id);
        CHECK(print_layer_height(preset_interactor.selected_printer_preset()) == 0.13);
    }

    SECTION("saving the changes when another print preset is selected")
    {
        std::optional<std::string> other_print_id;
        const auto& selected = preset_interactor.selected_printer_preset();
        for (const auto& [print, is_runtime] :
             preset_interactor.get_print_presets(selected.hw_config.id, selected.printer.id))
        {
            if (print.get().id != saved.print_id && !is_runtime)
                other_print_id = print.get().id;
        }
        REQUIRE(other_print_id.has_value());
        preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Save;
        preset_dialog_manager.new_name  = "print A";
        // As the sidebar does: the unsaved changes are resolved first, here saved.
        const auto select_other_print = [&]
        {
            REQUIRE(
                Slic3r::Biz::Preset::PresetSelectionCheck::
                    can_select_print_preset(preset_interactor, *other_print_id)
            );
            preset_interactor.select_print_preset(*other_print_id, true);
        };
        // As before the failure was reported in the print settings: the failure ends the switch
        // before it changes anything, so that the changes are not discarded.
        CHECK_THROWS(select_other_print());

        // The other print preset is not selected, the changes are kept.
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(read_file(path) == saved_file);
        CHECK(files_in_dir() == saved_files);
        const SelectedState not_switched{preset_interactor.selected_printer_preset()};
        CHECK(not_switched.print_id == saved.print_id);
        CHECK(print_layer_height(not_switched.preset) == 0.13);

        fs::permissions(preset_dir, dir_permissions);
        select_other_print();
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(read_file(path) != saved_file);
        CHECK(preset_interactor.selected_printer_preset().print.id == *other_print_id);
    }

    SECTION(
        "saving the changes when another print preset is selected, the preset file cannot be "
        "replaced"
    )
    {
        // Only the last step fails: the file aside is written and read back, but a directory is
        // where the preset file is, as a read-only preset file on Windows.
        fs::permissions(preset_dir, dir_permissions);
        fs::remove(path);
        fs::create_directories(path / "keep");
        std::optional<std::string> other_print_id;
        const auto& selected = preset_interactor.selected_printer_preset();
        for (const auto& [print, is_runtime] :
             preset_interactor.get_print_presets(selected.hw_config.id, selected.printer.id))
        {
            if (print.get().id != saved.print_id && !is_runtime)
                other_print_id = print.get().id;
        }
        REQUIRE(other_print_id.has_value());
        preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Save;
        preset_dialog_manager.new_name  = "print A";
        const auto select_other_print   = [&]
        {
            REQUIRE(
                Slic3r::Biz::Preset::PresetSelectionCheck::
                    can_select_print_preset(preset_interactor, *other_print_id)
            );
            preset_interactor.select_print_preset(*other_print_id, true);
        };
        // The failure ends the switch before it changes anything, as when the preset file
        // could not be opened before, so that the changes are not discarded.
        CHECK_THROWS(select_other_print());
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(fs::is_directory(path));
        for (const auto& file : files_in_dir())
            CHECK(!file.ends_with(".saving"));
        const SelectedState not_switched{preset_interactor.selected_printer_preset()};
        CHECK(not_switched.print_id == saved.print_id);
        CHECK(print_layer_height(not_switched.preset) == 0.13);

        fs::remove_all(path);
        select_other_print();
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(fs::is_regular_file(path));
        CHECK(preset_interactor.selected_printer_preset().print.id == *other_print_id);
    }

#ifdef __linux__
    SECTION(
        "saving the changes when another print preset is selected, the file written aside cannot "
        "be published"
    )
    {
        // The data of the file aside is written, but renaming it from its temporary name fails, as
        // in a folder which lets the user create and write files but not delete them on Windows.
        // Unlike data which could not be written, it ends the switch.
        fs::permissions(preset_dir, dir_permissions);
        std::optional<std::string> other_print_id;
        const auto& selected = preset_interactor.selected_printer_preset();
        for (const auto& [print, is_runtime] :
             preset_interactor.get_print_presets(selected.hw_config.id, selected.printer.id))
        {
            if (print.get().id != saved.print_id && !is_runtime)
                other_print_id = print.get().id;
        }
        REQUIRE(other_print_id.has_value());
        preset_dialog_manager.operation = Slic3r::Biz::Preset::PresetDiffOperation::Save;
        preset_dialog_manager.new_name  = "print A";
        const auto select_other_print   = [&]
        {
            REQUIRE(
                Slic3r::Biz::Preset::PresetSelectionCheck::
                    can_select_print_preset(preset_interactor, *other_print_id)
            );
            preset_interactor.select_print_preset(*other_print_id, true);
        };
        {
            const Tests::ScopedRenameFailure rename_failure{preset_dir, ".saving", EACCES};
            CHECK_THROWS(select_other_print());
            CHECK(rename_failure.failed_renames() == 1);
        }
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(read_file(path) == saved_file);
        CHECK(files_in_dir() == saved_files);
        const SelectedState not_switched{preset_interactor.selected_printer_preset()};
        CHECK(not_switched.print_id == saved.print_id);
        CHECK(print_layer_height(not_switched.preset) == 0.13);

        select_other_print();
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(read_file(path) != saved_file);
        CHECK(preset_interactor.selected_printer_preset().print.id == *other_print_id);
    }
#endif
}

TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A preset with a name close to the file name limit can be saved",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.starts_with("Prusa XL 0.4"); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);

    // The file name has 231 bytes, many file systems allow 255.
    const std::string name(220, 'L');
#ifdef _WIN32
    // Without the long path support, a path has at most 259 characters on Windows.
    if (preset_interactor
            .selected_user_preset_path(Slic3r::Domain::Preset::PresetKind::FdmPrint, name)
            .wstring()
            .size()
        > 259)
    {
        SKIP("The path of the preset file is too long");
    }
#endif
    preset_dialog_manager.new_name = name;
    preset_dialog_manager.print_tool_names_provider =
        [&](const auto& original, const auto& required)
    { return suggested_names(preset_interactor, original, required, name); };
    preset_interactor.save_user_tool_print_presets();

    CHECK(preset_dialog_manager.save_errors.empty());
    CHECK(
        Slic3r::Domain::Preset::short_name(preset_interactor.selected_printer_preset().print.name)
        == name
    );
    CHECK(
        fs::exists(preset_interactor.selected_user_preset_path(
            Slic3r::Domain::Preset::PresetKind::FdmPrint,
            name
        ))
    );
}

namespace {

struct ProjectLoadCapture final : public Slic3r::Biz::IProjectsChangedListener
{
    bool loaded{false};
    bool failed{false};

    void on_project_loaded(Slic3r::Domain::SelectionId) override
    {
        loaded = true;
    }

    void on_project_load_failed(const std::string&) override
    {
        failed = true;
    }
};

} // namespace

TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A project with a layer height of no tool print preset shows its presets",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    using Slic3r::Domain::Preset::PresetKind;
    using NamesPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::NamesPerKindMap;
    using SlotsPerKindMap = Slic3r::Biz::Preset::IPresetDialogManager::SlotsPerKindMap;

    const std::string printer_name = GENERATE(
        std::string{"Prusa CORE One INDX 4T"},
        std::string{"Prusa XL 2T "},
        std::string{"Prusa XL 0.4"}
    );
    INFO(printer_name);

    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [&printer_name](const auto& item) { return item.name.starts_with(printer_name); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);

    // No tool print preset of the bundle applies to this layer height.
    const double layer_height = 0.17;
    set_print_layer_height(preset_interactor, layer_height);
    const SelectedState stored{preset_interactor.selected_printer_preset()};

    const fs::path path =
        fs::temp_directory_path() / fs::unique_path("save-invariant-%%%%-%%%%.3mf");
    Slic3r::store_3mf(path.string(), workbench.project(project_interactor.selected_project_id()));

    ProjectLoadCapture capture;
    project_interactor.add_listener<Slic3r::Biz::IProjectsChangedListener>(&capture);
    project_interactor.load_project(path);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!capture.loaded && !capture.failed && std::chrono::steady_clock::now() < deadline) {
        main_thread_dispatcher.dispatch_enqueued();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    project_interactor.remove_listener<Slic3r::Biz::IProjectsChangedListener>(&capture);
    fs::remove(path);
    REQUIRE(capture.loaded);

    // The loaded project shows the presets and values it was saved with.
    const SelectedState loaded{preset_interactor.selected_printer_preset()};
    CHECK(print_layer_height(loaded.preset) == layer_height);
    CHECK(
        Slic3r::Domain::Preset::short_name(loaded.print_name)
        == Slic3r::Domain::Preset::short_name(stored.print_name)
    );
    CHECK(diff_keys(loaded.preset.print.config_box(), stored.preset.print.config_box()).empty());
    REQUIRE(loaded.preset.tools.size() == stored.preset.tools.size());
    for (size_t slot = 0; slot < stored.preset.tools.size(); ++slot) {
        INFO("tool " << slot);
        CHECK(loaded.tool_names[slot] == stored.tool_names[slot]);
        CHECK(diff_keys(
                  loaded.preset.tools[slot].config_box(),
                  stored.preset.tools[slot].config_box()
        )
                  .empty());
    }

    // Saving the presets of the project does not change them either.
    const SlotsPerKindMap saved_with_print = preset_interactor.presets_to_save_with_print();
    preset_dialog_manager.new_name         = "project print";
    preset_dialog_manager.print_tool_names_provider =
        [](const NamesPerKindMap& original, const SlotsPerKindMap&)
    {
        NamesPerKindMap names;
        for (const auto& [kind, original_names] : original) {
            for (size_t slot = 0; slot < original_names.size(); ++slot) {
                names[kind].push_back(
                    Slic3r::Domain::Preset::is_print(kind) ?
                        std::string{"project print"} :
                        fmt::format("project {} {}", int(kind), slot)
                );
            }
        }
        return names;
    };
    preset_interactor.save_user_tool_print_presets();
    const SelectedState saved{preset_interactor.selected_printer_preset()};
    CHECK(Slic3r::Domain::Preset::short_name(saved.print_name) == "project print");
    CHECK(print_layer_height(saved.preset) == layer_height);
    CHECK(diff_keys(saved.preset.print.config_box(), loaded.preset.print.config_box()).empty());
    REQUIRE(saved.preset.tools.size() == loaded.preset.tools.size());
    for (size_t slot = 0; slot < loaded.preset.tools.size(); ++slot) {
        INFO("tool " << slot);
        CHECK(
            diff_keys(saved.preset.tools[slot].config_box(), loaded.preset.tools[slot].config_box())
                .empty()
        );
    }
    CHECK(saved.material_ids.size() == loaded.material_ids.size());
}

TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Save Preset does not replace a preset file that is not a loaded preset",
    "[PresetInteractor][preset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto& hw_config   = preset_interactor.current_printer_config();
    const auto path_of      = [&](const std::string& name)
    {
        return Slic3r::Biz::Preset::IO::preset_path(
            bundle_paths,
            Slic3r::Domain::Preset::PresetKind::FdmPrint,
            name,
            hw_config.vendor_id,
            hw_config.repo_id
        );
    };
    const auto read = [](const fs::path& path)
    {
        std::ifstream file(path.string());
        return std::string{std::istreambuf_iterator<char>(file), {}};
    };
    const auto change_print = [&](double brim_width)
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [brim_width](auto& p) { p.set(brim_width); }
        );
    };

    SECTION("a file only on disk, e.g. imported but not loaded yet")
    {
        preset_dialog_manager.new_name = "Only on disk";
        const fs::path path            = path_of(preset_dialog_manager.new_name);
        fs::create_directories(path.parent_path());
        {
            std::ofstream file(path.string());
            file << "written by another program\n";
        }
        const auto count_files = [&]
        {
            return std::
                distance(fs::directory_iterator(path.parent_path()), fs::directory_iterator{});
        };
        const auto files_before = count_files();

        change_print(2.0);
        preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmPrint, 0);

        CHECK(read(path) == "written by another program\n");
        REQUIRE(preset_dialog_manager.save_errors.size() == 1);
        CHECK(
            preset_dialog_manager.save_errors.front().find("exists already") != std::string::npos
        );
        CHECK(find_by_name(preset_interactor.print_presets().items(), "Only on disk") == nullptr);
        // No file of the save is left.
        CHECK(count_files() == files_before);
    }
    SECTION("a loaded preset of that name")
    {
        preset_dialog_manager.new_name = "Known";
        const fs::path path            = path_of(preset_dialog_manager.new_name);
        change_print(2.0);
        preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmPrint, 0);
        REQUIRE(fs::exists(path));
        const std::string first = read(path);

        change_print(3.0);
        preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmPrint, 0);
        CHECK(preset_dialog_manager.save_errors.empty());
        CHECK(read(path) != first);
        CHECK(find_by_name(preset_interactor.print_presets().items(), "Known") != nullptr);
    }
}

namespace {

/**
 * @brief The name of the first override of @p box which is enabled, or disabled, as @p enabled says,
 * and which is not one of @p other_than.
 */
std::optional<std::string> find_override(
    const Slic3r::Domain::ConfigBox& box,
    bool enabled,
    const std::set<std::string>& other_than = {}
)
{
    for (const auto& item : box.overrides.all_items()) {
        if (box.overrides.get(item.name()).has_value() == enabled
            && !other_than.contains(item.name()))
            return item.name();
    }
    return std::nullopt;
}

} // namespace

// Fork issue #223: an override the system preset enables and the user disabled was enabled again
// by saving, as the saved file stored its value, and a stored value enables an override.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A disabled override of a material preset stays disabled after saving",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.starts_with("Prusa XL 0.4"); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);

    const auto material_box = [](const Slic3r::Biz::Preset::PresetInteractor& interactor)
        -> const Slic3r::Domain::ConfigBox&
    { return interactor.selected_printer_preset().materials.at(0).config_box(); };
    INFO(preset_interactor.selected_printer_preset().materials.at(0).name);
    // An override the system preset enables (e.g. the travel lift of a PLA), one it does not enable
    // and the user enables, and one the user enables and disables again (the system preset does not
    // enable it either, e.g. ASA).
    const auto enabled_by_system = find_override(material_box(preset_interactor), true);
    const auto enabled_by_user   = find_override(material_box(preset_interactor), false);
    REQUIRE(enabled_by_system.has_value());
    REQUIRE(enabled_by_user.has_value());
    const auto toggled_by_user =
        find_override(material_box(preset_interactor), false, {*enabled_by_user});
    REQUIRE(toggled_by_user.has_value());
    INFO(*enabled_by_system << ", " << *enabled_by_user << ", " << *toggled_by_user);

    const auto set_override = [&](const std::string& key, bool enable)
    {
        const Slic3r::Domain::ConfigItem item = *material_box(preset_interactor).find(key).item;
        preset_interactor.set_item_override(item, enable, 0);
    };
    set_override(*enabled_by_system, false);
    set_override(*enabled_by_user, true);
    set_override(*toggled_by_user, true);
    set_override(*toggled_by_user, false);
    const SelectedState before{preset_interactor.selected_printer_preset()};
    const auto& before_box = before.preset.materials.at(0).config_box();
    REQUIRE_FALSE(before_box.overrides.get(*enabled_by_system).has_value());
    REQUIRE(before_box.overrides.get(*enabled_by_user).has_value());
    REQUIRE_FALSE(before_box.overrides.get(*toggled_by_user).has_value());

    preset_dialog_manager.new_name = "material A";
    preset_interactor.save_user_preset(Slic3r::Domain::Preset::PresetKind::FdmMaterial, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());

    const SelectedState after{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(after.material_names.at(0)) == "material A");
    // The presets as evaluated from the saved file.
    const auto& evaluated =
        preset_interactor
            .get_material_preset(
                after.preset.hw_config.id,
                after.printer_id,
                after.print_id,
                0,
                after.material_ids.at(0)
            )
            .first.get();
    for (const auto* box : {&after.preset.materials.at(0).config_box(), &evaluated.config_box()}) {
        CHECK_FALSE(box->overrides.get(*enabled_by_system).has_value());
        CHECK(box->overrides.get(*enabled_by_user).has_value());
        CHECK_FALSE(box->overrides.get(*toggled_by_user).has_value());
        CHECK(diff_keys(*box, before_box).empty());
    }
}

// Fork issue #223: a saved user preset stores a disabled override as nil, saving it again keeps it
// disabled, and enabling the override again stores its value.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A disabled override of a saved material preset stays disabled until it is enabled again",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    using Slic3r::Domain::Preset::PresetKind;
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.starts_with("Prusa XL 0.4"); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);

    const auto material_box = [](const Slic3r::Biz::Preset::PresetInteractor& interactor)
        -> const Slic3r::Domain::ConfigBox&
    { return interactor.selected_printer_preset().materials.at(0).config_box(); };
    // An override the system preset enables, and its value there.
    const auto key = find_override(material_box(preset_interactor), true);
    REQUIRE(key.has_value());
    INFO(preset_interactor.selected_printer_preset().materials.at(0).name << ", " << *key);
    const Slic3r::Domain::ConfigValue system_value =
        material_box(preset_interactor).find(*key).item->value();
    const auto set_override = [&](bool enable)
    {
        const Slic3r::Domain::ConfigItem item = *material_box(preset_interactor).find(*key).item;
        preset_interactor.set_item_override(item, enable, 0);
    };
    // Saves the selected material preset as "material A", and checks it as selected after saving
    // and as evaluated from the saved file against the configuration before saving.
    const auto save_and_check = [&](bool enabled)
    {
        const SelectedState before{preset_interactor.selected_printer_preset()};
        const auto& before_box = before.preset.materials.at(0).config_box();
        REQUIRE(before_box.overrides.get(*key).has_value() == enabled);
        preset_dialog_manager.new_name = "material A";
        preset_interactor.save_user_preset(PresetKind::FdmMaterial, 0);
        REQUIRE(preset_dialog_manager.save_errors.empty());

        const SelectedState after{preset_interactor.selected_printer_preset()};
        REQUIRE(Slic3r::Domain::Preset::short_name(after.material_names.at(0)) == "material A");
        const auto& evaluated =
            preset_interactor
                .get_material_preset(
                    after.preset.hw_config.id,
                    after.printer_id,
                    after.print_id,
                    0,
                    after.material_ids.at(0)
                )
                .first.get();
        CHECK(evaluated.origin == Slic3r::Domain::Preset::PresetOrigin::User);
        for (const auto* box :
             {&after.preset.materials.at(0).config_box(), &evaluated.config_box()})
        {
            const auto value = box->overrides.get(*key);
            CHECK(value.has_value() == enabled);
            if (enabled && value.has_value())
                CHECK(value->value() == system_value);
            CHECK(diff_keys(*box, before_box).empty());
        }
    };

    set_override(false);
    INFO("saved from the system preset");
    save_and_check(false);
    INFO("saved again unchanged");
    save_and_check(false);
    // The user enables the override again, with the value of the system preset.
    set_override(true);
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        0,
        *key,
        [&system_value](auto& item) { item.set(system_value); }
    );
    INFO("saved with the override enabled again");
    save_and_check(true);
}

// Fork issue #223: the same for a material preset whose system preset does not apply to the values
// it is saved with (here the layer height), so the saved preset inherits from it unconditionally.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A disabled override of an SLA material preset stays disabled after saving for another layer "
    "height",
    "[PresetInteractor][preset][SaveInvariant]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto* printer     = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [](const auto& item) { return item.name.find("SL1S") != std::string::npos; }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);
    REQUIRE(
        preset_interactor.selected_printer_preset().technology()
        == Slic3r::Domain::PrinterTechnology::SLA
    );

    // A material whose system preset for the layer height enables an override, e.g. the support
    // pillar diameter.
    std::optional<std::string> material_id;
    std::optional<std::string> key;
    {
        const auto& selected = preset_interactor.selected_printer_preset();
        for (const auto& [material, is_runtime] : preset_interactor.get_material_presets(
                 selected.hw_config.id,
                 selected.printer.id,
                 selected.print.id,
                 0
             ))
        {
            key = find_override(material.get().config_box(), true);
            if (key.has_value()) {
                material_id = material.get().id;
                break;
            }
        }
    }
    REQUIRE(material_id.has_value());
    preset_interactor.select_material_preset(0, *material_id);
    const auto material_box = [](const Slic3r::Biz::Preset::PresetInteractor& interactor)
        -> const Slic3r::Domain::ConfigBox&
    { return interactor.selected_printer_preset().materials.at(0).config_box(); };
    INFO(preset_interactor.selected_printer_preset().materials.at(0).name << ", " << *key);
    REQUIRE(material_box(preset_interactor).overrides.get(*key).has_value());
    const Slic3r::Domain::ConfigItem item = *material_box(preset_interactor).find(*key).item;
    preset_interactor.set_item_override(item, false, 0);
    // No system material preset applies to this layer height.
    set_print_layer_height(preset_interactor, 0.04);
    const SelectedState before{preset_interactor.selected_printer_preset()};
    const auto& before_box = before.preset.materials.at(0).config_box();
    REQUIRE_FALSE(before_box.overrides.get(*key).has_value());

    preset_dialog_manager.new_name = "print A";
    preset_dialog_manager.print_tool_names_provider =
        [&](const auto& original, const auto& required)
    { return suggested_names(preset_interactor, original, required, "print A"); };
    preset_interactor.save_user_tool_print_presets();
    REQUIRE(preset_dialog_manager.save_errors.empty());

    const SelectedState after{preset_interactor.selected_printer_preset()};
    REQUIRE(Slic3r::Domain::Preset::short_name(after.print_name) == "print A");
    // The material preset was saved with the print preset.
    REQUIRE(after.material_ids.at(0) != before.material_ids.at(0));
    const auto& evaluated =
        preset_interactor
            .get_material_preset(
                after.preset.hw_config.id,
                after.printer_id,
                after.print_id,
                0,
                after.material_ids.at(0)
            )
            .first.get();
    for (const auto* box : {&after.preset.materials.at(0).config_box(), &evaluated.config_box()}) {
        CHECK_FALSE(box->overrides.get(*key).has_value());
        CHECK(diff_keys(*box, before_box).empty());
    }
}

namespace {

using Slic3r::Domain::Preset::PresetKind;
using Slic3r::Domain::Preset::PresetOrigin;

const Slic3r::Biz::Preset::PresetItem&
selected_item(const Slic3r::Biz::Preset::PresetItemObservableList& list)
{
    REQUIRE(list.selected_index() != Slic3r::Domain::INVALID_ID);
    return list.items().at(list.selected_index());
}

fs::path user_preset_path(
    const Slic3r::Biz::Preset::IO::BundlePaths& bundle_paths,
    const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    PresetKind kind,
    const std::string& name
)
{
    const auto& hw_config = preset_interactor.current_printer_config();
    return Slic3r::Biz::Preset::IO::
        preset_path(bundle_paths, kind, name, hw_config.vendor_id, hw_config.repo_id);
}

/** @brief The value of @p key in the selected material preset of @p slot. */
Slic3r::Domain::ConfigValue material_value(
    const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    size_t slot,
    const std::string& key
)
{
    const auto found =
        preset_interactor.selected_printer_preset().materials.at(slot).config_box().find(key);
    REQUIRE(found.item != nullptr);
    return found.item->value();
}

/** @brief Whether @p key of the selected material preset of @p slot is an unsaved edit. */
bool material_edited(
    const Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    size_t slot,
    const std::string& key
)
{
    const auto& selected = preset_interactor.selected_printer_preset();
    const auto& original =
        preset_interactor
            .get_material_preset(
                selected.hw_config.id,
                selected.printer.id,
                selected.print.id,
                slot,
                selected.materials.at(slot).id
            )
            .first.get();
    const auto keys = diff_keys(selected.materials.at(slot).config_box(), original.config_box());
    return std::ranges::find(keys, key) != keys.end();
}

/** @brief Selects the printer configuration @p name starts with, which must exist. */
void select_printer_config_named(
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    const std::string& name
)
{
    const auto* printer = find_if<Slic3r::Biz::Preset::PresetItem>(
        preset_interactor.printer_configs().items(),
        [&name](const auto& item) { return item.name.starts_with(name); }
    );
    REQUIRE(printer != nullptr);
    preset_interactor.select_printer_config(printer->hw_printer_config_id);
}

/**
 * @brief Saves the selected preset of @p kind (a material: of @p slot) as the user preset @p name.
 */
void save_as_user_preset(
    Slic3r::Biz::Preset::PresetInteractor& preset_interactor,
    TestPresetDialogManager& preset_dialog_manager,
    PresetKind kind,
    size_t slot,
    const std::string& name
)
{
    preset_dialog_manager.new_name = name;
    preset_interactor.save_user_preset(kind, slot);
    REQUIRE(preset_dialog_manager.save_errors.empty());
}

} // namespace

// Fork issue #222: a user preset another one is saved over is detached (deleted from the bundle),
// and a project which uses it keeps it as a preset of its own. The copy it got was lost before.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A project keeps a user preset another one is saved over",
    "[PresetInteractor][preset][SaveOverKeepsProjectCopy]"
)
{
    auto& preset_interactor        = project_interactor.preset_interactor();
    const auto project_a           = project_interactor.new_project();
    preset_dialog_manager.new_name = "Target";
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    const Slic3r::Domain::Preset::SelectedPreset selected_a =
        preset_interactor.selected_printer_preset();
    REQUIRE(selected_a.print.name == "Target");

    // Another project saves another print preset over it.
    const auto project_b = project_interactor.new_project();
    REQUIRE(preset_interactor.selected_printer_preset().print.id != selected_a.print.id);
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(3.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    REQUIRE(preset_interactor.selected_printer_preset().print.id != selected_a.print.id);

    // Checked before project A is selected again, which would not find its print preset.
    const auto [kept, kept_is_runtime] = preset_interactor.get_print_preset_unsafe(
        project_a,
        selected_a.hw_config.id,
        selected_a.printer.id,
        selected_a.print.id
    );
    REQUIRE(kept != nullptr);
    CHECK(kept_is_runtime);
    CHECK(kept->name == "Target");

    project_interactor.select_project(project_a);
    CHECK(preset_interactor.selected_printer_preset().print.id == selected_a.print.id);
    CHECK(selected_item(preset_interactor.print_presets()).id == selected_a.print.id);
    CHECK(selected_item(preset_interactor.print_presets()).origin == PresetOrigin::Runtime);
    // The tool print and material presets selected with it are kept with it.
    const auto& selected = preset_interactor.selected_printer_preset();
    REQUIRE_FALSE(selected.tools.empty());
    for (size_t tool = 0; tool < selected.tools.size(); ++tool) {
        CHECK(
            preset_interactor
                .get_tool_print_preset_unsafe(
                    project_a,
                    selected.hw_config.id,
                    selected.printer.id,
                    selected.print.id,
                    tool,
                    selected.tools[tool].id
                )
                .first
            != nullptr
        );
    }
    for (size_t slot = 0; slot < selected.materials.size(); ++slot) {
        CHECK(
            preset_interactor
                .get_material_preset_unsafe(
                    project_a,
                    selected.hw_config.id,
                    selected.printer.id,
                    selected.print.id,
                    slot,
                    selected.materials[slot].id
                )
                .first
            != nullptr
        );
    }
    project_interactor.remove_project(project_b);
}

// Fork issue #222: a user print preset is deleted with its file, the selection falls back to the
// system preset it was saved from, and a system preset is never deleted.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Delete a user print preset",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor           = project_interactor.preset_interactor();
    const std::string system_print_id = preset_interactor.selected_printer_preset().print.id;
    REQUIRE(preset_interactor.selected_printer_preset().print.origin == PresetOrigin::System);

    INFO("a system preset");
    CHECK_FALSE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));
    CHECK_FALSE(preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0).has_value());
    CHECK(preset_interactor.selected_printer_preset().print.id == system_print_id);

    preset_dialog_manager.new_name = "To delete";
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    const fs::path path =
        user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmPrint, "To delete");
    REQUIRE(fs::exists(path));
    REQUIRE(selected_item(preset_interactor.print_presets()).name == "To delete");
    REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));
    // Unsaved changes of the deleted preset are lost.
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(3.0); }
    );

    INFO("the user preset");
    const auto deleted = preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(deleted.has_value());
    CHECK_FALSE(fs::exists(path));
    CHECK(find_by_name(preset_interactor.print_presets().items(), "To delete") == nullptr);
    CHECK(preset_interactor.selected_printer_preset().print.id == system_print_id);
    CHECK(selected_item(preset_interactor.print_presets()).id == system_print_id);
    CHECK_FALSE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));
    const auto& selected = preset_interactor.selected_printer_preset();
    const auto& system_print =
        preset_interactor
            .get_print_preset(selected.hw_config.id, selected.printer.id, system_print_id)
            .first.get();
    CHECK(diff_keys(selected.print.config_box(), system_print.config_box()).empty());

    INFO("after a restart");
    preset_interactor.load_preset_bundle(bundle_paths);
    CHECK(find_by_name(preset_interactor.print_presets().items(), "To delete") == nullptr);
}

// Fork issue #222
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Delete a user printer preset",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor             = project_interactor.preset_interactor();
    const std::string hw_config_id      = preset_interactor.selected_printer_preset().hw_config.id;
    const std::string system_printer_id = preset_interactor.selected_printer_preset().printer.id;
    CHECK_FALSE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrinter, 0));

    preset_dialog_manager.new_name = "Printer to delete";
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Printer,
        0,
        "z_offset",
        [](auto& p) { p.set(0.1); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrinter, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    const fs::path path = user_preset_path(
        bundle_paths,
        preset_interactor,
        PresetKind::FdmPrinter,
        "Printer to delete"
    );
    REQUIRE(fs::exists(path));
    REQUIRE(selected_item(preset_interactor.printer_presets()).name == "Printer to delete");
    REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrinter, 0));

    REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmPrinter, 0).has_value());
    CHECK_FALSE(fs::exists(path));
    CHECK(
        find_by_name(preset_interactor.printer_presets().items(), "Printer to delete") == nullptr
    );
    CHECK(preset_interactor.selected_printer_preset().hw_config.id == hw_config_id);
    CHECK(preset_interactor.selected_printer_preset().printer.id == system_printer_id);
    CHECK(selected_item(preset_interactor.printer_presets()).id == system_printer_id);
}

// Fork issue #222
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Delete a user material preset",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const std::string system_material_id =
        preset_interactor.selected_printer_preset().materials.at(0).id;
    CHECK_FALSE(preset_interactor.can_delete_user_preset(PresetKind::FdmMaterial, 0));

    preset_dialog_manager.new_name = "Material to delete";
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        0,
        "temperature",
        [](auto& p) { p.set(211); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmMaterial, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    const fs::path path = user_preset_path(
        bundle_paths,
        preset_interactor,
        PresetKind::FdmMaterial,
        "Material to delete"
    );
    REQUIRE(fs::exists(path));
    REQUIRE(selected_item(preset_interactor.material_presets().at(0)).name == "Material to delete");
    REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmMaterial, 0));

    REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmMaterial, 0).has_value());
    CHECK_FALSE(fs::exists(path));
    CHECK(
        find_by_name(preset_interactor.material_presets().at(0).items(), "Material to delete")
        == nullptr
    );
    CHECK(preset_interactor.selected_printer_preset().materials.at(0).id == system_material_id);
    CHECK(selected_item(preset_interactor.material_presets().at(0)).id == system_material_id);
}

// Fork issue #222: another project which uses the deleted preset keeps it as a preset of its own,
// with the presets selected with it.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A project keeps a deleted user preset",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto project_a    = project_interactor.new_project();

    const auto check_kept = [&](PresetKind kind, const std::string& name)
    {
        const auto project_b = project_interactor.new_project();
        const auto list      = [&]() -> const Slic3r::Biz::Preset::PresetItemObservableList&
        {
            if (Slic3r::Domain::Preset::is_printer(kind))
                return preset_interactor.printer_presets();
            if (Slic3r::Domain::Preset::is_print(kind))
                return preset_interactor.print_presets();
            return preset_interactor.material_presets().at(0);
        };
        const auto* user_item = find_by_name(list().items(), name);
        REQUIRE(user_item != nullptr);
        if (Slic3r::Domain::Preset::is_printer(kind)) {
            preset_interactor.select_printer_preset(user_item->hw_printer_config_id, user_item->id);
        } else if (Slic3r::Domain::Preset::is_print(kind)) {
            preset_interactor.select_print_preset(user_item->id);
        } else {
            preset_interactor.select_material_preset(0, user_item->id);
        }
        REQUIRE(preset_interactor.can_delete_user_preset(kind, 0));
        REQUIRE(preset_interactor.delete_user_preset(kind, 0).has_value());
        CHECK(find_by_name(list().items(), name) == nullptr);

        project_interactor.select_project(project_a);
        const auto& selected    = preset_interactor.selected_printer_preset();
        const std::string& kept = Slic3r::Domain::Preset::is_printer(kind) ?
            selected.printer.name :
            Slic3r::Domain::Preset::is_print(kind) ?
            selected.print.name :
            selected.materials.at(0).name;
        CHECK(kept == name);
        const auto* kept_item = find_by_name(list().items(), name);
        REQUIRE(kept_item != nullptr);
        CHECK(kept_item->origin == PresetOrigin::Runtime);
        CHECK(selected_item(list()).id == kept_item->id);
        CHECK_FALSE(preset_interactor.can_delete_user_preset(kind, 0));
        // The presets selected with it are kept with it.
        CHECK(
            preset_interactor
                .get_print_preset_unsafe(
                    project_a,
                    selected.hw_config.id,
                    selected.printer.id,
                    selected.print.id
                )
                .first
            != nullptr
        );
        // The tool print presets too: without them, the project could not be selected again.
        REQUIRE_FALSE(selected.tools.empty());
        for (size_t tool = 0; tool < selected.tools.size(); ++tool) {
            CHECK(
                preset_interactor
                    .get_tool_print_preset_unsafe(
                        project_a,
                        selected.hw_config.id,
                        selected.printer.id,
                        selected.print.id,
                        tool,
                        selected.tools[tool].id
                    )
                    .first
                != nullptr
            );
            CHECK(
                selected_item(preset_interactor.tool_presets().at(tool)).id
                == selected.tools[tool].id
            );
        }
        for (size_t slot = 0; slot < selected.materials.size(); ++slot) {
            CHECK(
                preset_interactor
                    .get_material_preset_unsafe(
                        project_a,
                        selected.hw_config.id,
                        selected.printer.id,
                        selected.print.id,
                        slot,
                        selected.materials[slot].id
                    )
                    .first
                != nullptr
            );
        }
        project_interactor.remove_project(project_b);
    };

    SECTION("a print preset")
    {
        preset_dialog_manager.new_name = "Kept print";
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(2.0); }
        );
        preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
        REQUIRE(preset_dialog_manager.save_errors.empty());
        check_kept(PresetKind::FdmPrint, "Kept print");
    }
    SECTION("a printer preset")
    {
        preset_dialog_manager.new_name = "Kept printer";
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Printer,
            0,
            "z_offset",
            [](auto& p) { p.set(0.1); }
        );
        preset_interactor.save_user_preset(PresetKind::FdmPrinter, 0);
        REQUIRE(preset_dialog_manager.save_errors.empty());
        check_kept(PresetKind::FdmPrinter, "Kept printer");
    }
    SECTION("a material preset")
    {
        preset_dialog_manager.new_name = "Kept material";
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Filament,
            0,
            "temperature",
            [](auto& p) { p.set(213); }
        );
        preset_interactor.save_user_preset(PresetKind::FdmMaterial, 0);
        REQUIRE(preset_dialog_manager.save_errors.empty());
        check_kept(PresetKind::FdmMaterial, "Kept material");
    }
}

// Fork issue #222: a user preset another user preset inherits from is not deleted, the other one
// would not load any more.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A user preset another one inherits from is not deleted",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor        = project_interactor.preset_interactor();
    preset_dialog_manager.new_name = "Parent";
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    preset_interactor.save_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE(preset_dialog_manager.save_errors.empty());
    const std::string parent_id = preset_interactor.selected_printer_preset().print.id;
    const fs::path parent_path =
        user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmPrint, "Parent");
    REQUIRE(fs::exists(parent_path));

    // A user preset written by hand, which inherits from the saved one.
    Slic3r::Biz::Preset::IO::PresetLoader loader;
    std::mutex loader_mutex;
    loader.load(parent_path.string(), loader_mutex, PresetOrigin::User);
    REQUIRE(loader.presets().at(PresetKind::FdmPrint).size() == 1);
    Slic3r::Domain::Preset::RootPresetNode child =
        loader.presets().at(PresetKind::FdmPrint).front();
    const std::function<void(Slic3r::Domain::Preset::PresetNode&)> rename =
        [&rename](Slic3r::Domain::Preset::PresetNode& node)
    {
        node.id += " child";
        for (auto& variant : node.variants)
            rename(variant);
    };
    rename(child);
    child.name = "Child";
    child.unconditional_inherits.push_back(parent_id);
    const fs::path child_path =
        user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmPrint, "Child");
    Slic3r::Biz::Preset::IO::save_transformed_preset_as_user(child, child_path.string());
    preset_interactor.load_preset_bundle(bundle_paths);

    const auto* parent = find_by_name(preset_interactor.print_presets().items(), "Parent");
    REQUIRE(parent != nullptr);
    preset_interactor.select_print_preset(parent->id);
    REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));
    const auto deleted = preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error().find("Child") != std::string::npos);
    CHECK(fs::exists(parent_path));
    CHECK(fs::exists(child_path));
    CHECK(find_by_name(preset_interactor.print_presets().items(), "Parent") != nullptr);
    CHECK(preset_interactor.selected_printer_preset().print.id == parent_id);
}

// Fork issue #222, review: deleting a material keeps the unsaved edits of the other slots.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "Deleting a user material keeps the unsaved edits of the other slots",
    "[PresetInteractor][preset][DeleteUserPreset][DeleteKeepsEdits]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    select_printer_config_named(preset_interactor, "Prusa CORE One INDX 4T");
    REQUIRE(preset_interactor.selected_printer_preset().materials.size() >= 2);

    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        0,
        "temperature",
        [](auto& p) { p.set(211); }
    );
    save_as_user_preset(
        preset_interactor,
        preset_dialog_manager,
        PresetKind::FdmMaterial,
        0,
        "Material to delete"
    );
    REQUIRE(selected_item(preset_interactor.material_presets().at(0)).name == "Material to delete");
    // An unsaved edit in slot 1.
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        1,
        "temperature",
        [](auto& p) { p.set(242); }
    );
    const Slic3r::Domain::ConfigValue edited = material_value(preset_interactor, 1, "temperature");
    REQUIRE(material_edited(preset_interactor, 1, "temperature"));

    REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmMaterial, 0).has_value());
    CHECK(selected_item(preset_interactor.material_presets().at(0)).name != "Material to delete");
    CHECK(material_value(preset_interactor, 1, "temperature") == edited);
    CHECK(material_edited(preset_interactor, 1, "temperature"));
}

// Fork issue #222, review: a material selected in several slots switches in all of them, the
// unsaved edit of another slot stays.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A user material selected in several slots is deleted from all of them",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    select_printer_config_named(preset_interactor, "Prusa CORE One INDX 4T");
    REQUIRE(preset_interactor.selected_printer_preset().materials.size() >= 3);
    const std::string system_material_id =
        preset_interactor.selected_printer_preset().materials.at(0).id;

    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        0,
        "temperature",
        [](auto& p) { p.set(212); }
    );
    save_as_user_preset(
        preset_interactor,
        preset_dialog_manager,
        PresetKind::FdmMaterial,
        0,
        "Shared material"
    );
    const auto* in_slot_1 =
        find_by_name(preset_interactor.material_presets().at(1).items(), "Shared material");
    REQUIRE(in_slot_1 != nullptr);
    preset_interactor.select_material_preset(1, in_slot_1->id);
    REQUIRE(selected_item(preset_interactor.material_presets().at(1)).name == "Shared material");
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Filament,
        2,
        "temperature",
        [](auto& p) { p.set(243); }
    );
    const Slic3r::Domain::ConfigValue edited = material_value(preset_interactor, 2, "temperature");

    REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmMaterial, 0).has_value());
    for (size_t slot : {0, 1}) {
        INFO("slot " << slot);
        const auto& item = selected_item(preset_interactor.material_presets().at(slot));
        CHECK(item.name != "Shared material");
        CHECK(item.origin == PresetOrigin::System);
        CHECK(preset_interactor.selected_printer_preset().materials.at(slot).id == item.id);
    }
    CHECK(preset_interactor.selected_printer_preset().materials.at(0).id == system_material_id);
    CHECK(
        find_by_name(preset_interactor.material_presets().at(1).items(), "Shared material")
        == nullptr
    );
    CHECK(material_value(preset_interactor, 2, "temperature") == edited);
}

// Fork issue #222, review: deleting a print or a printer preset keeps the unsaved edits of the
// presets selected with it, as switching to another preset with "Transfer" does.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Deleting a user print or printer preset keeps the unsaved edits of the other presets",
    "[PresetInteractor][preset][DeleteUserPreset][DeleteKeepsEdits]"
)
{
    project_interactor.new_project();
    auto& preset_interactor  = project_interactor.preset_interactor();
    const auto edit_material = [&]
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Filament,
            0,
            "temperature",
            [](auto& p) { p.set(214); }
        );
        REQUIRE(material_edited(preset_interactor, 0, "temperature"));
        return material_value(preset_interactor, 0, "temperature");
    };
    const auto z_offset = [&]
    {
        return preset_interactor.selected_printer_preset()
            .printer.config_box()
            .find("z_offset")
            .item->value();
    };
    const auto edit_tool_override = [&]
    {
        const auto* perimeter_speed =
            preset_interactor.selected_printer_preset()
                .tools.at(0)
                .config_box()
                .find("perimeter_speed")
                .item;
        REQUIRE(perimeter_speed != nullptr);
        preset_interactor.set_item_override(*perimeter_speed, true, 0);
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Tool,
            0,
            "perimeter_speed",
            [](auto& item) { item.set(23.); }
        );
    };
    const auto tool_override = [&]
    {
        return preset_interactor.selected_printer_preset().tools.at(0).config_box().overrides.get(
            "perimeter_speed"
        );
    };

    SECTION("a print preset")
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(2.0); }
        );
        save_as_user_preset(
            preset_interactor,
            preset_dialog_manager,
            PresetKind::FdmPrint,
            0,
            "Print to delete"
        );
        const Slic3r::Domain::ConfigValue material = edit_material();
        edit_tool_override();
        const auto edited_tool = tool_override();
        REQUIRE(edited_tool.has_value());
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Printer,
            0,
            "z_offset",
            [](auto& p) { p.set(0.15); }
        );
        const Slic3r::Domain::ConfigValue printer = z_offset();

        REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0).has_value());
        CHECK(selected_item(preset_interactor.print_presets()).name != "Print to delete");
        CHECK(material_value(preset_interactor, 0, "temperature") == material);
        CHECK(material_edited(preset_interactor, 0, "temperature"));
        const auto kept_tool = tool_override();
        REQUIRE(kept_tool.has_value());
        CHECK(kept_tool->value() == edited_tool->value());
        CHECK(z_offset() == printer);
    }
    SECTION("a printer preset")
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Printer,
            0,
            "z_offset",
            [](auto& p) { p.set(0.1); }
        );
        save_as_user_preset(
            preset_interactor,
            preset_dialog_manager,
            PresetKind::FdmPrinter,
            0,
            "Printer to delete"
        );
        const Slic3r::Domain::ConfigValue material = edit_material();
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [](auto& p) { p.set(4.0); }
        );
        const auto brim_width = [&]
        {
            return preset_interactor.selected_printer_preset()
                .print.config_box()
                .find("brim_width")
                .item->value();
        };
        const Slic3r::Domain::ConfigValue print = brim_width();
        edit_tool_override();
        const auto edited_tool = tool_override();
        REQUIRE(edited_tool.has_value());

        REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmPrinter, 0).has_value());
        CHECK(selected_item(preset_interactor.printer_presets()).name != "Printer to delete");
        CHECK(material_value(preset_interactor, 0, "temperature") == material);
        CHECK(material_edited(preset_interactor, 0, "temperature"));
        CHECK(brim_width() == print);
        const auto kept_tool = tool_override();
        REQUIRE(kept_tool.has_value());
        CHECK(kept_tool->value() == edited_tool->value());
    }
}

// Fork issue #222, review: another config container of the same project which uses the deleted
// preset keeps a copy of it, the container it is deleted from switches.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "Another config container of the project keeps a deleted user preset",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    save_as_user_preset(
        preset_interactor,
        preset_dialog_manager,
        PresetKind::FdmPrint,
        0,
        "Shared"
    );
    const auto first           = preset_interactor.selected_printer_preset();
    const auto first_container = project_interactor.selected_config_container_id();

    const auto second_container = project_interactor.add_config_container();
    project_interactor.select_config_container(second_container);
    preset_interactor.select_printer_config(first.hw_config.id);
    preset_interactor.select_printer_preset(first.hw_config.id, first.printer.id);
    const auto* shared = find_by_name(preset_interactor.print_presets().items(), "Shared");
    REQUIRE(shared != nullptr);
    preset_interactor.select_print_preset(shared->id);
    REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));

    REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0).has_value());
    CHECK(preset_interactor.selected_printer_preset().print.id != first.print.id);
    // The copy belongs to the project, so this container offers it too, as a project preset.
    if (const auto* copy = find_by_name(preset_interactor.print_presets().items(), "Shared")) {
        CHECK(copy->origin == PresetOrigin::Runtime);
    }
    CHECK_FALSE(
        fs::exists(
            user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmPrint, "Shared")
        )
    );

    project_interactor.select_config_container(first_container);
    CHECK(preset_interactor.selected_printer_preset().print.id == first.print.id);
    const auto* kept = find_by_name(preset_interactor.print_presets().items(), "Shared");
    REQUIRE(kept != nullptr);
    CHECK(kept->origin == PresetOrigin::Runtime);
    CHECK(selected_item(preset_interactor.print_presets()).id == kept->id);
}

// Fork issue #222, review: a preset file which cannot be removed leaves everything as it was.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A user preset whose file cannot be removed is not deleted",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    preset_interactor.set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [](auto& p) { p.set(2.0); }
    );
    save_as_user_preset(
        preset_interactor,
        preset_dialog_manager,
        PresetKind::FdmPrint,
        0,
        "Undeletable"
    );
    const std::string id = preset_interactor.selected_printer_preset().print.id;
    const fs::path path =
        user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmPrint, "Undeletable");
    REQUIRE(fs::exists(path));
    // A non-empty directory in place of the file cannot be removed, not even by root.
    fs::remove(path);
    fs::create_directories(path / "keep");
    REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));

    const auto deleted = preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0);
    REQUIRE_FALSE(deleted.has_value());
    CHECK(deleted.error().find("could not be deleted") != std::string::npos);
    CHECK(fs::exists(path / "keep"));
    CHECK(preset_interactor.selected_printer_preset().print.id == id);
    CHECK(find_by_name(preset_interactor.print_presets().items(), "Undeletable") != nullptr);
    CHECK(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));
    fs::remove_all(path);
}

// Fork issue #222, review: the file and the node of a deleted preset go together, so a file which
// holds another preset too, or two files with the same preset id, are refused.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A user preset whose file or id is shared is not deleted",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const auto save         = [&](const std::string& name, double brim_width)
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Print,
            0,
            "brim_width",
            [brim_width](auto& p) { p.set(brim_width); }
        );
        save_as_user_preset(
            preset_interactor,
            preset_dialog_manager,
            PresetKind::FdmPrint,
            0,
            name
        );
        return user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmPrint, name);
    };
    const auto read_file = [](const fs::path& file)
    {
        std::ifstream stream{file.string(), std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{stream}, {}};
    };
    const auto check_refused = [&](const std::string& name, const std::string& other)
    {
        const auto* item = find_by_name(preset_interactor.print_presets().items(), name);
        REQUIRE(item != nullptr);
        preset_interactor.select_print_preset(item->id);
        REQUIRE(preset_interactor.can_delete_user_preset(PresetKind::FdmPrint, 0));
        const auto deleted = preset_interactor.delete_user_preset(PresetKind::FdmPrint, 0);
        REQUIRE_FALSE(deleted.has_value());
        INFO(deleted.error());
        // Named as the user sees them, not by their ids.
        CHECK(deleted.error().find(name) != std::string::npos);
        CHECK(deleted.error().find(other) != std::string::npos);
        CHECK(find_by_name(preset_interactor.print_presets().items(), name) != nullptr);
    };

    SECTION("a file with two presets")
    {
        const fs::path first    = save("First", 2.0);
        const fs::path second   = save("Second", 3.0);
        std::string second_yaml = read_file(second);
        if (second_yaml.starts_with("---"))
            second_yaml.erase(0, second_yaml.find('\n') + 1);
        {
            std::ofstream stream{first.string(), std::ios::binary | std::ios::app};
            stream << "\n---\n" << second_yaml;
        }
        fs::remove(second);
        preset_interactor.load_preset_bundle(bundle_paths);
        REQUIRE(find_by_name(preset_interactor.print_presets().items(), "Second") != nullptr);
        check_refused("First", "Second");
        CHECK(fs::exists(first));
    }
    SECTION("two files with the same preset")
    {
        const fs::path original = save("Twin", 2.0);
        const fs::path copy = original.parent_path() / ("copy of " + original.filename().string());
        fs::copy_file(original, copy);
        preset_interactor.load_preset_bundle(bundle_paths);
        check_refused("Twin", "Twin");
        CHECK(fs::exists(original));
        CHECK(fs::exists(copy));
    }
}

// Fork issue #222, review: a user material which was not saved from a system preset is replaced
// by a system material of the same type.
TEST_CASE_METHOD(
    BundledProfilesInteractorFixture,
    "A deleted user material without its system preset falls back to one of the same type",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    const std::string system_id = selected_item(preset_interactor.material_presets().at(0)).id;
    const auto set_petg         = [&]
    {
        preset_interactor.set_preset_value(
            Slic3r::Domain::FDMConfigLocation::Filament,
            0,
            "filament_type",
            [](auto& p) { p.set(std::string{"PETG"}); }
        );
    };
    SECTION("only system materials of that type") {}
    // Fork issue #222, review round 2: a user material of the same type, with the shortest
    // "Prusament" name, is not selected instead of a system one.
    SECTION("a user material of that type too")
    {
        set_petg();
        save_as_user_preset(
            preset_interactor,
            preset_dialog_manager,
            PresetKind::FdmMaterial,
            0,
            "Prusament X"
        );
        preset_interactor.select_material_preset(0, system_id);
        REQUIRE(selected_item(preset_interactor.material_presets().at(0)).id == system_id);
    }
    set_petg();
    save_as_user_preset(
        preset_interactor,
        preset_dialog_manager,
        PresetKind::FdmMaterial,
        0,
        "No parent"
    );
    const fs::path path =
        user_preset_path(bundle_paths, preset_interactor, PresetKind::FdmMaterial, "No parent");
    REQUIRE(fs::exists(path));

    // The same preset, as if it was not saved from a system preset.
    Slic3r::Biz::Preset::IO::PresetLoader loader;
    std::mutex loader_mutex;
    loader.load(path.string(), loader_mutex, PresetOrigin::User);
    REQUIRE(loader.presets().at(PresetKind::FdmMaterial).size() == 1);
    Slic3r::Domain::Preset::RootPresetNode node =
        loader.presets().at(PresetKind::FdmMaterial).front();
    const std::function<void(Slic3r::Domain::Preset::PresetNode&)> forget_base =
        [&forget_base](Slic3r::Domain::Preset::PresetNode& n)
    {
        n.features.erase(Slic3r::Biz::Preset::IO::FEATURE_BASED_ID);
        for (auto& variant : n.variants)
            forget_base(variant);
    };
    forget_base(node);
    Slic3r::Biz::Preset::IO::save_transformed_preset_as_user(node, path.string());
    preset_interactor.load_preset_bundle(bundle_paths);
    const auto* user =
        find_by_name(preset_interactor.material_presets().at(0).items(), "No parent");
    REQUIRE(user != nullptr);
    preset_interactor.select_material_preset(0, user->id);
    {
        const auto& material = preset_interactor.selected_printer_preset().materials.at(0);
        REQUIRE(material.name == user->name);
        REQUIRE_FALSE(material.features.contains(Slic3r::Biz::Preset::IO::FEATURE_BASED_ID));
    }

    REQUIRE(preset_interactor.delete_user_preset(PresetKind::FdmMaterial, 0).has_value());
    const auto& item = selected_item(preset_interactor.material_presets().at(0));
    INFO(item.name);
    CHECK(item.origin == PresetOrigin::System);
    CHECK(material_value(preset_interactor, 0, "filament_type").get<std::string>() == "PETG");
}

// Fork issue #222, review round 3: a deleted user preset is no longer a favorite, and the
// migration of favorites of earlier versions does not bring it back.
TEST_CASE_METHOD(
    LoadedProjectInteractorFixture,
    "A deleted user preset is no longer a favorite",
    "[PresetInteractor][preset][DeleteUserPreset]"
)
{
    project_interactor.new_project();
    auto& preset_interactor = project_interactor.preset_interactor();
    select_printer_config_by_name(preset_interactor, "Prusa CORE One 0.4 HF");
    Slic3r::App::AppSettingsAdvanced settings;

    SECTION("a material preset")
    {
        const Slic3r::Biz::Preset::PresetItem prusament =
            material_item(preset_interactor, "Prusament PLA");
        preset_interactor.select_material_preset(0, prusament.id);
        save_as_user_preset(
            preset_interactor,
            preset_dialog_manager,
            PresetKind::FdmMaterial,
            0,
            "Favorite material"
        );
        const Slic3r::Biz::Preset::PresetItem user =
            material_item(preset_interactor, "Favorite material");
        REQUIRE(user.origin == PresetOrigin::User);
        REQUIRE(!user.root_id.empty());
        preset_interactor.select_material_preset(0, user.id);

        settings.toggle_material_favorite_preset(prusament.root_id);
        settings.toggle_material_favorite_preset(user.root_id);
        // As an earlier version stored it: the id of the variant.
        settings.material_favorite_presets.insert(user.id);

        const auto deleted = preset_interactor.delete_user_preset(PresetKind::FdmMaterial, 0);
        REQUIRE(deleted.has_value());
        CHECK(deleted->kind == PresetKind::FdmMaterial);
        CHECK(deleted->ids.contains(user.id));
        CHECK(deleted->ids.contains(user.root_id));
        CHECK_FALSE(deleted->ids.contains(std::string{}));
        Slic3r::App::remove_favorites_of_deleted_preset(settings, *deleted);
        CHECK(
            settings.material_favorite_presets
            == Slic3r::App::AppSettingsAdvanced::MaterialFavoritePresets{prusament.root_id}
        );

        settings.use_root_ids_for_material_favorites(preset_interactor.material_variant_root_ids());
        CHECK(
            settings.material_favorite_presets
            == Slic3r::App::AppSettingsAdvanced::MaterialFavoritePresets{prusament.root_id}
        );
        CHECK(settings.printer_favorite_presets.empty());
    }
    SECTION("a printer preset")
    {
        const Slic3r::Biz::Preset::PresetItem system =
            selected_item(preset_interactor.printer_presets());
        save_as_user_preset(
            preset_interactor,
            preset_dialog_manager,
            PresetKind::FdmPrinter,
            0,
            "Favorite printer"
        );
        const Slic3r::Biz::Preset::PresetItem user =
            selected_item(preset_interactor.printer_presets());
        REQUIRE(user.name == "Favorite printer");
        REQUIRE(user.origin == PresetOrigin::User);

        // Favorites per printer configuration (#227), and one of a version before them.
        settings.add_printer_favorite_preset(system.id, system.hw_printer_config_id);
        settings.add_printer_favorite_preset(user.id, user.hw_printer_config_id);
        settings.toggle_printer_favorite_preset("an older favorite", "", {});
        settings.toggle_material_favorite_preset("a material");
        REQUIRE(settings.contains_printer_favorite_preset(user.id, user.hw_printer_config_id));
        REQUIRE(
            settings.printer_favorite_configs.at(user.id)
            == std::set<std::string>{user.hw_printer_config_id}
        );

        const auto deleted = preset_interactor.delete_user_preset(PresetKind::FdmPrinter, 0);
        REQUIRE(deleted.has_value());
        CHECK(deleted->kind == PresetKind::FdmPrinter);
        CHECK(deleted->ids.contains(user.id));
        Slic3r::App::remove_favorites_of_deleted_preset(settings, *deleted);
        CHECK(
            settings.printer_favorite_presets
            == Slic3r::App::AppSettingsAdvanced::
                PrinterFavoritePresets{system.id, "an older favorite"}
        );
        CHECK_FALSE(settings.printer_favorite_config_ids.contains(user.id));
        CHECK(settings.printer_favorite_config_id(system.id) == system.hw_printer_config_id);
        CHECK(
            settings.printer_favorite_configs
            == Slic3r::App::AppSettingsAdvanced::
                PrinterFavoriteConfigs{{system.id, {system.hw_printer_config_id}}}
        );
        CHECK_FALSE(settings.contains_printer_favorite_preset(user.id, ""));
        CHECK(settings.contains_printer_favorite_preset("an older favorite", "any configuration"));
        CHECK(
            settings.material_favorite_presets
            == Slic3r::App::AppSettingsAdvanced::MaterialFavoritePresets{"a material"}
        );
    }
}
