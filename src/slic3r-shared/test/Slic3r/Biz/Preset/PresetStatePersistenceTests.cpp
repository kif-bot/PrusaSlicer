#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/BeforeReplaceScope.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/LockAttemptScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/App/AppSettingsAdvanced.hpp"
#include "Slic3r/App/PrinterFavoriteStar.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/App/Scene/IGizmo.hpp"
#include "Slic3r/App/Scene/IGizmoController.hpp"
#include "Slic3r/App/Undo/Store.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/FileOpen/ArchiveTestUtils.hpp"
#include "Slic3r/Biz/FileOpen/FileLoadJob.hpp"
#include "Slic3r/Biz/FileOpen/FileOpeningInteractor.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"

namespace {

namespace fs = boost::filesystem;
using nlohmann::ordered_json;
using Slic3r::Biz::Preset::FavoritePrinter;
using Slic3r::Biz::Preset::PresetInteractor;
using Slic3r::Biz::Preset::PresetItem;
using Slic3r::Biz::Preset::PresetItemObservableList;
using Slic3r::Biz::Preset::PresetStateRestoreReport;
using Slic3r::Biz::Preset::PresetStateSaveResult;
using Slic3r::Biz::Preset::SelectedPresetIds;
using Slot   = PresetStateRestoreReport::Slot;
namespace IO = Slic3r::Biz::Preset::IO;

/**
 * @brief A data folder of the application, which several runs of the application use one after
 * another.
 */
struct DataFolder
{
    const fs::path root{fs::temp_directory_path() / fs::unique_path()};
    IO::BundlePaths paths;

    /**
     * @param profiles By default the profile bundles shipped with the application: the printers
     * with several tools and several material presets for them.
     */
    explicit DataFolder(const fs::path& profiles = fs::path{TEST_RESOURCES_DIR}) :
        paths{IO::BundlePaths::make_test_runtime(profiles)}
    {
        paths.user_config_path     = (root / "configs").string();
        paths.user_printer_configs = true;
    }

    ~DataFolder()
    {
        boost::system::error_code error;
        fs::remove_all(root, error);
        fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), error);
    }

    fs::path printer_configs_file() const
    {
        return root / "configs" / IO::USER_PRINTER_CONFIGS_FILE_NAME;
    }

    fs::path selection_file() const
    {
        return root / "configs" / IO::PRESET_SELECTION_FILE_NAME;
    }
};

/**
 * @brief One run of the application, as far as the presets go: the preset bundle is loaded, the
 * first project is created and the stored selection is restored.
 */
/** @brief The gizmos of the desktop application, which the undo store needs: none is active. */
struct NoGizmoController : Slic3r::App::Scene::IGizmoController
{
    void deactivate_current_tool() override {}

    void activate_tool(Slic3r::App::Scene::ToolType) override {}

    Slic3r::App::Scene::ToolType current_tool_type() const override
    {
        return Slic3r::App::Scene::ToolType::None;
    }

    Slic3r::App::Undo::ToolsState tools_state() const override
    {
        return {};
    }

    void set_tools_state(const Slic3r::App::Undo::ToolsState&) override {}

    Slic3r::App::Scene::NodePickResults repick() const override
    {
        return {};
    }
};

struct Run
{
    NoGizmoController gizmo_controller;
    Slic3r::Domain::Workbench workbench;
    Slic3r::App::Platform::StdMainThreadDispatcher main_thread_dispatcher;
    /** @brief Null in a second instance, which uses those of the first one. */
    std::unique_ptr<Tests::AppInstanceMessageHandlerScope> app_instance_message_handler_scope;
    std::unique_ptr<Tests::JobManagerScope> job_manager_scope;
    Slic3r::Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Biz::ProjectInteractor
        project_interactor{workbench, main_thread_dispatcher, thumbnail_image_generator};
    /** @brief The printer configuration of a new project without a selection: the default one. */
    std::string default_config_id;
    PresetStateRestoreReport report;

    /**
     * @param favorite_printer With it, new projects start as in the desktop application: with
     * the selection of the active project, or with this favorite printer preset (none when
     * empty). Without it, as in the command line application: with the default printer.
     * @param undo_store With the undo store of the desktop application, which takes the first
     * snapshot of each project when it is loaded.
     * @param second_instance Another instance of the application at the same time as a Run
     * which exists already: it shares that Run's process-wide platform services.
     */
    explicit Run(
        const IO::BundlePaths& paths,
        std::optional<std::function<FavoritePrinter()>> favorite_printer = std::nullopt,
        bool undo_store                                                  = false,
        bool second_instance                                             = false
    ) :
        app_instance_message_handler_scope{
            second_instance ?
                nullptr :
                std::make_unique<Tests::AppInstanceMessageHandlerScope>(main_thread_dispatcher)
        },
        job_manager_scope{
            second_instance ?
                nullptr :
                std::make_unique<Tests::JobManagerScope>(main_thread_dispatcher)
        }
    {
        if (undo_store) {
            auto store = std::make_unique<Slic3r::App::Undo::Store>(project_interactor);
            store->set_gizmo_controller(&gizmo_controller);
            project_interactor.set_undo_provider(std::move(store));
        }
        presets().set_use_hw_config_short_name(false);
        presets().load_preset_bundle(paths);
        if (favorite_printer) {
            presets().keep_last_selection_for_new_projects(std::move(*favorite_printer));
        }
        // As the desktop application: the first project gets the stored selection.
        presets().read_preset_selection();
        project_interactor.new_project();
        {
            Slic3r::Domain::ConfigContainer config_container;
            presets().initialize_config_container_with_default(config_container);
            default_config_id = config_container.selected_preset().hw_config.id;
        }
        report = presets().restore_preset_selection();
    }

    ~Run()
    {
        main_thread_dispatcher.close();
    }

    PresetInteractor& presets()
    {
        return project_interactor.preset_interactor();
    }

    const Slic3r::Domain::Preset::PrinterConfigs& printer_configs() const
    {
        return workbench.preset_bundle().printer_configs;
    }

    std::string config_id_of_template(const std::string& template_id) const
    {
        for (const auto& [id, config] : printer_configs()) {
            if (config.template_id == template_id) {
                return id;
            }
        }
        return {};
    }
};

std::string other_item_id(const PresetItemObservableList& list, const std::string& id)
{
    for (size_t i = 0, n = list.items().size(); i < n; ++i) {
        if (list.items().at(i).id != id) {
            return list.items().at(i).id;
        }
    }
    return {};
}

/** @brief Id of the item of @p list named @p name, otherwise of the first item. */
std::string item_id_named_or_first(const PresetItemObservableList& list, const std::string& name)
{
    for (size_t i = 0, n = list.items().size(); i < n; ++i) {
        if (list.items().at(i).name == name) {
            return list.items().at(i).id;
        }
    }
    return list.items().size() > 0 ? list.items().at(0).id : std::string{};
}

/** @brief The value @p key of the configuration of @p preset, as a string. */
template <typename Preset>
std::string config_value(const Preset& preset, const char* key)
{
    const auto* item = preset.config_box().items.find(key);
    REQUIRE(item != nullptr);
    return item->value().template get<std::string>();
}

ordered_json read_json(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    REQUIRE(file.is_open());
    return ordered_json::parse(file);
}

void write_text(const fs::path& path, const std::string& content)
{
    fs::create_directories(path.parent_path());
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

std::string read_text(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

/** @brief The entry of the file of printer configurations @p json with the id @p id. */
ordered_json& config_entry(ordered_json& json, const std::string& id)
{
    for (ordered_json& entry : json.at("printer_configs")) {
        if (entry.value("config_id", "") == id) {
            return entry;
        }
    }
    FAIL("No entry " << id);
    throw std::logic_error("unreachable");
}

/** @brief Files of @p folder whose name starts with @p prefix. */
std::vector<fs::path> files_starting_with(const fs::path& folder, const std::string& prefix)
{
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(folder)) {
        if (entry.path().filename().string().starts_with(prefix)) {
            files.push_back(entry.path());
        }
    }
    return files;
}

/**
 * @brief Selects a printer which is not the default one, and a print preset and a material
 * preset which are not the defaults of that printer.
 */
SelectedPresetIds select_non_default_presets(Run& run)
{
    PresetInteractor& presets           = run.presets();
    const SelectedPresetIds default_ids = presets.selected_preset_ids();

    const std::string xl_id = run.config_id_of_template("xl-5t");
    REQUIRE(!xl_id.empty());
    REQUIRE(xl_id != default_ids.hw_config_id);
    presets.select_printer_config(xl_id);

    const std::string print_id =
        other_item_id(presets.print_presets(), presets.selected_preset_ids().print_id);
    REQUIRE(!print_id.empty());
    presets.select_print_preset(print_id);

    REQUIRE(presets.material_presets().size() > 0);
    const std::string material_id = other_item_id(
        presets.material_presets().at(0),
        presets.selected_preset_ids().material_ids.at(0)
    );
    REQUIRE(!material_id.empty());
    presets.select_material_preset(0, material_id);

    const SelectedPresetIds selected = presets.selected_preset_ids();
    REQUIRE(selected.hw_config_id == xl_id);
    REQUIRE(selected.print_id == print_id);
    REQUIRE(selected.material_ids.at(0) == material_id);
    return selected;
}

/**
 * @brief Runs the application once to select non-default presets and store them, then changes the
 * stored selection with @p modify.
 */
SelectedPresetIds
store_selection(const DataFolder& folder, const std::function<void(ordered_json&)>& modify)
{
    SelectedPresetIds selected;
    {
        Run run{folder.paths};
        selected = select_non_default_presets(run);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    ordered_json json = read_json(folder.selection_file());
    modify(json);
    write_text(folder.selection_file(), json.dump(4));
    return selected;
}

/**
 * @brief Ids of the printer configurations which a file can store: not those which the files of
 * hardware configurations do not support (see Config::get_hw_config_issue()).
 */
std::set<std::string> storable_config_ids(const Run& run)
{
    std::set<std::string> ids;
    for (const auto& [id, config] : run.printer_configs()) {
        if (!Slic3r::Biz::Config::get_hw_config_issue(config)) {
            ids.insert(id);
        }
    }
    return ids;
}

bool is_default_printer(Run& run)
{
    return run.presets().selected_preset_ids().hw_config_id == run.default_config_id;
}

bool reported(const PresetStateRestoreReport& report, Slot slot, size_t index = 0)
{
    return std::ranges::any_of(
        report.not_restored_presets,
        [slot, index](const auto& preset) { return preset.slot == slot && preset.index == index; }
    );
}

/** @brief Replaces the only occurrence of @p from in @p text by @p to. */
std::string replace_once(std::string text, const std::string& from, const std::string& to)
{
    const size_t position = text.find(from);
    REQUIRE(position != std::string::npos);
    REQUIRE(text.find(from, position + 1) == std::string::npos);
    return text.replace(position, from.size(), to);
}

/**
 * @brief The text of the profile @p path with LF line ends, also in a checkout which converts
 * them to CRLF.
 */
std::string read_profile(const fs::path& path)
{
    std::string text = read_text(path);
    std::erase(text, '\r');
    return text;
}

/**
 * @brief Profiles of a preset update: the small test bundle with a second printer preset of the
 * CORE One, which no print preset is for. In a new folder @p root, which the caller removes.
 */
fs::path profiles_with_printer_preset_without_prints(const fs::path& root)
{
    const fs::path source = Tests::get_datadir() / "presets";
    const fs::path vendor = root / "presets" / "prusa-research-fff" / "PrusaResearch";
    for (const auto& entry : fs::recursive_directory_iterator(source)) {
        const fs::path target = root / "presets" / fs::relative(entry.path(), source);
        if (fs::is_directory(entry.path())) {
            fs::create_directories(target);
        } else {
            fs::copy_file(entry.path(), target);
        }
    }
    // A feature of printer presets, which only the new printer preset has.
    write_text(
        vendor / "vendor.yaml",
        replace_once(
            read_profile(vendor / "vendor.yaml"),
            "features:\n  printer:\n",
            "features:\n  presets:\n    printer:\n      no_prints:\n        default: false\n"
            "  printer:\n"
        )
    );
    std::string printer = read_profile(vendor / "preset-printer-coreone.yaml");
    printer             = replace_once(printer, "id: 9oiDZIygQrOmKuZubkyK+g", "id: no-prints");
    printer             = replace_once(
        printer,
        "  name: Prusa CORE One\n  id: P6ZsQDqxQUuKdhiVLj/hcg\n",
        "  name: A Prusa CORE One without prints\n  id: no-prints-coreone\n"
                    "  features:\n    no_prints: true\n"
    );
    printer = replace_once(printer, "id: EQiG/w4URV2KPIajbrrqdA", "id: no-prints-mmu");
    write_text(vendor / "preset-printer-a-no-prints.yaml", printer);
    // No print preset for it.
    const std::string condition =
        "printer.base_model == \"COREONE\" or printer.base_model == "
        "\"MK4\" or printer.base_model == \"XL\" or "
        "printer.base_model == \"MK3.5\"";
    write_text(
        vendor / "preset-print-fdm.yaml",
        replace_once(
            read_profile(vendor / "preset-print-fdm.yaml"),
            "- condition: " + condition + "\n",
            "- condition: '! printer.no_prints and (" + condition + ")'\n"
        )
    );
    return root;
}

/** @brief Removes a folder at the end of a scope. */
struct TemporaryFolder
{
    const fs::path path{fs::temp_directory_path() / fs::unique_path()};

    ~TemporaryFolder()
    {
        boost::system::error_code error;
        fs::remove_all(path, error);
    }
};

/** @brief @p json with the members of each of its objects in the reverse order. */
ordered_json reversed_members(const ordered_json& json)
{
    if (json.is_object()) {
        ordered_json result = ordered_json::object();
        std::vector<std::pair<std::string, ordered_json>> members;
        for (const auto& [key, value] : json.items()) {
            members.emplace_back(key, reversed_members(value));
        }
        for (auto it = members.rbegin(); it != members.rend(); ++it) {
            result[it->first] = std::move(it->second);
        }
        return result;
    }
    if (json.is_array()) {
        ordered_json result = ordered_json::array();
        for (const ordered_json& value : json) {
            result.push_back(reversed_members(value));
        }
        return result;
    }
    return json;
}

} // namespace

TEST_CASE(
    "A changed printer configuration keeps its tools and its id after a restart",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl_id;
    std::set<std::string> first_run_ids;
    {
        Run run{folder.paths};
        xl_id = run.config_id_of_template("xl-5t");
        REQUIRE(!xl_id.empty());
        run.presets().select_printer_config(xl_id);

        // The fifth tool gets a 0.6 mm nozzle, the other ones keep their 0.4 mm nozzles.
        REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));
        REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
        const auto& xl = run.printer_configs().at(xl_id);
        REQUIRE(xl.tools.size() == 5);
        REQUIRE(xl.tools.at(0).id == "0.4");
        REQUIRE(xl.tools.at(4).id == "0.6");

        first_run_ids = storable_config_ids(run);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    Run restarted{folder.paths};
    CHECK(restarted.report.empty());

    // The same configurations with the same ids, and no new one made from a template.
    CHECK(storable_config_ids(restarted) == first_run_ids);

    REQUIRE(restarted.printer_configs().contains(xl_id));
    const auto& xl = restarted.printer_configs().at(xl_id);
    REQUIRE(xl.tools.size() == 5);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(xl.tools.at(i).id == "0.4");
    }
    CHECK(xl.tools.at(4).id == "0.6");

    // The changed printer was the selected one.
    CHECK(restarted.presets().selected_preset_ids().hw_config_id == xl_id);
    CHECK(restarted.presets().current_printer_config().tools.at(4).id == "0.6");
}

TEST_CASE("The selected presets survive a restart", "[PresetStatePersistence]")
{
    DataFolder folder;
    const SelectedPresetIds selected = store_selection(folder, [](ordered_json&) {});

    Run restarted{folder.paths};
    CHECK(restarted.report.empty());
    CHECK(restarted.report.printer_config_restored);

    const SelectedPresetIds restored = restarted.presets().selected_preset_ids();
    CHECK(restored.hw_config_id == selected.hw_config_id);
    CHECK(restored.printer_id == selected.printer_id);
    CHECK(restored.print_id == selected.print_id);
    CHECK(restored.tool_ids == selected.tool_ids);
    CHECK(restored.material_ids == selected.material_ids);
}

TEST_CASE(
    "A stored preset which no longer exists is replaced by its default",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;

    SECTION("print preset")
    {
        const SelectedPresetIds selected = store_selection(
            folder,
            [](ordered_json& json)
            { json["print"] = {{"id", "missing-print"}, {"name", "Gone print"}}; }
        );

        Run restarted{folder.paths};
        PresetInteractor& presets        = restarted.presets();
        const SelectedPresetIds restored = presets.selected_preset_ids();
        CHECK(restored.hw_config_id == selected.hw_config_id);
        CHECK(restored.printer_id == selected.printer_id);
        CHECK(restarted.report.printer_config_restored);

        // The default print preset of the printer.
        CHECK(
            restored.print_id
            == item_id_named_or_first(
                presets.print_presets(),
                config_value(presets.selected_printer_preset().printer, "default_print")
            )
        );
        REQUIRE(reported(restarted.report, Slot::Print));
        CHECK(restarted.report.not_restored_presets.front().name == "Gone print");

        // Each other slot has its stored preset, or it is reported: nothing is lost silently.
        for (size_t i = 0; i < restored.tool_ids.size(); ++i) {
            CHECK((
                restored.tool_ids[i] == selected.tool_ids[i]
                || reported(restarted.report, Slot::ToolPrint, i)
            ));
        }
        for (size_t i = 0; i < restored.material_ids.size(); ++i) {
            CHECK((
                restored.material_ids[i] == selected.material_ids[i]
                || reported(restarted.report, Slot::Material, i)
            ));
        }
    }

    SECTION("tool preset")
    {
        const SelectedPresetIds selected = store_selection(
            folder,
            [](ordered_json& json)
            { json["tool_prints"][0] = {{"id", "missing-tool"}, {"name", "Gone tool"}}; }
        );

        Run restarted{folder.paths};
        PresetInteractor& presets        = restarted.presets();
        const SelectedPresetIds restored = presets.selected_preset_ids();
        CHECK(restored.hw_config_id == selected.hw_config_id);
        CHECK(restored.print_id == selected.print_id);
        CHECK(restored.material_ids == selected.material_ids);
        for (size_t i = 1; i < restored.tool_ids.size(); ++i) {
            CHECK(restored.tool_ids[i] == selected.tool_ids[i]);
        }
        // The default tool preset of the restored print preset.
        CHECK(
            restored.tool_ids.at(0)
            == item_id_named_or_first(
                presets.tool_presets().at(0),
                config_value(presets.selected_printer_preset().print, "default_tool_print")
            )
        );

        REQUIRE(restarted.report.not_restored_presets.size() == 1);
        CHECK(restarted.report.not_restored_presets[0].slot == Slot::ToolPrint);
        CHECK(restarted.report.not_restored_presets[0].index == 0);
        CHECK(restarted.report.not_restored_presets[0].name == "Gone tool");
    }

    SECTION("material preset")
    {
        const SelectedPresetIds selected = store_selection(
            folder,
            [](ordered_json& json)
            { json["materials"][0] = {{"id", "missing-material"}, {"name", "Gone material"}}; }
        );

        Run restarted{folder.paths};
        PresetInteractor& presets        = restarted.presets();
        const SelectedPresetIds restored = presets.selected_preset_ids();
        CHECK(restored.hw_config_id == selected.hw_config_id);
        CHECK(restored.print_id == selected.print_id);
        CHECK(restored.tool_ids == selected.tool_ids);
        for (size_t i = 1; i < restored.material_ids.size(); ++i) {
            CHECK(restored.material_ids[i] == selected.material_ids[i]);
        }
        // The default material preset of the restored print preset.
        CHECK(
            restored.material_ids.at(0)
            == item_id_named_or_first(
                presets.material_presets().at(0),
                config_value(presets.selected_printer_preset().print, "default_material")
            )
        );

        REQUIRE(restarted.report.not_restored_presets.size() == 1);
        CHECK(restarted.report.not_restored_presets[0].slot == Slot::Material);
        CHECK(restarted.report.not_restored_presets[0].index == 0);
        CHECK(restarted.report.not_restored_presets[0].name == "Gone material");
    }
}

TEST_CASE(
    "A stored printer which no longer exists falls back to the default printer",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    store_selection(
        folder,
        [](ordered_json& json)
        { json["printer_config"] = {{"id", "missing-printer"}, {"name", "Gone printer"}}; }
    );

    Run restarted{folder.paths};
    CHECK(is_default_printer(restarted));
    CHECK(!restarted.report.printer_config_restored);
    REQUIRE(restarted.report.not_restored_presets.size() == 1);
    CHECK(restarted.report.not_restored_presets[0].slot == Slot::PrinterConfig);
    CHECK(restarted.report.not_restored_presets[0].name == "Gone printer");
}

TEST_CASE(
    "A stored printer preset which no longer exists is replaced by another one of its printer "
    "configuration",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    const SelectedPresetIds selected = store_selection(
        folder,
        [](ordered_json& json)
        { json["printer"] = {{"id", "missing-printer-preset"}, {"name", "Gone printer preset"}}; }
    );

    Run restarted{folder.paths};
    CHECK(restarted.report.printer_config_restored);
    const SelectedPresetIds restored = restarted.presets().selected_preset_ids();
    CHECK(restored.hw_config_id == selected.hw_config_id);
    CHECK(!restored.printer_id.empty());
    REQUIRE(!restarted.report.not_restored_presets.empty());
    CHECK(restarted.report.not_restored_presets[0].slot == Slot::Printer);
    CHECK(restarted.report.not_restored_presets[0].name == "Gone printer preset");
}

TEST_CASE(
    "Stored tool and material slots which the printer does not have are reported",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    const SelectedPresetIds selected = store_selection(
        folder,
        [](ordered_json& json)
        {
            json["tool_prints"].push_back({{"id", "tool-6"}, {"name", "Tool 6 preset"}});
            json["materials"].push_back({{"id", "material-6"}, {"name", "Material 6"}});
        }
    );

    Run restarted{folder.paths};
    CHECK(restarted.report.printer_config_restored);
    const SelectedPresetIds restored = restarted.presets().selected_preset_ids();
    CHECK(restored.tool_ids == selected.tool_ids);
    CHECK(restored.material_ids == selected.material_ids);
    REQUIRE(restarted.report.not_restored_presets.size() == 2);
    CHECK(reported(restarted.report, Slot::ToolPrint, selected.tool_ids.size()));
    CHECK(reported(restarted.report, Slot::Material, selected.material_ids.size()));
}

TEST_CASE(
    "A damaged selection file is kept as a copy and does not stop the start",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    {
        Run run{folder.paths};
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::string damaged       = "{\"version\": 1, \"printer_config\": ";
    const std::string damaged_again = "{\"version\": 1, \"print\": 5}";
    write_text(folder.selection_file(), damaged);

    SelectedPresetIds selected;
    {
        Run run{folder.paths};
        CHECK(!run.report.selection_error.empty());
        CHECK(!run.report.printer_config_restored);
        CHECK(is_default_printer(run));

        // Replaced meanwhile by something else which cannot be read: kept as well.
        write_text(folder.selection_file(), damaged_again);

        // The next selection is stored again, and what could not be read is kept.
        selected = select_non_default_presets(run);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::vector<fs::path> copies = files_starting_with(
        folder.selection_file().parent_path(),
        std::string{IO::PRESET_SELECTION_FILE_NAME} + ".damaged-"
    );
    std::multiset<std::string> contents;
    for (const fs::path& copy : copies) {
        contents.insert(read_text(copy));
    }
    CHECK(contents == std::multiset<std::string>{damaged, damaged_again});

    Run restarted{folder.paths};
    CHECK(restarted.report.empty());
    CHECK(restarted.presets().selected_preset_ids().hw_config_id == selected.hw_config_id);
}

TEST_CASE(
    "A selection file damaged while the application runs is kept as a copy",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    const SelectedPresetIds selected = store_selection(folder, [](ordered_json&) {});
    Run run{folder.paths};
    REQUIRE(run.report.empty());
    const std::string folder_path = folder.selection_file().parent_path().string();
    const std::string copy_prefix = std::string{IO::PRESET_SELECTION_FILE_NAME} + ".damaged-";

    // Replaced by a file which has a version, but not a selection.
    const std::string damaged = "{\"version\": 1, \"printer_config\": 5}";
    write_text(folder.selection_file(), damaged);
    run.presets().select_print_preset(
        other_item_id(run.presets().print_presets(), selected.print_id)
    );
    REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    std::vector<fs::path> copies = files_starting_with(folder_path, copy_prefix);
    REQUIRE(copies.size() == 1);
    CHECK(read_text(copies[0]) == damaged);
    CHECK(IO::load_preset_selection(folder.selection_file()).has_value());

    // Damaged again, differently: copied again.
    const std::string damaged_again = "{\"version\": 1, \"materials\": []}";
    write_text(folder.selection_file(), damaged_again);
    run.presets().select_print_preset(selected.print_id);
    REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    copies = files_starting_with(folder_path, copy_prefix);
    REQUIRE(copies.size() == 2);
    CHECK(
        std::ranges::count_if(
            copies,
            [&damaged_again](const fs::path& copy) { return read_text(copy) == damaged_again; }
        )
        == 1
    );
}

TEST_CASE(
    "A damaged file of printer configurations is kept as a copy and does not stop the start",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    const std::string damaged = "{\"version\": 1, \"printer_configs\": [";
    write_text(folder.printer_configs_file(), damaged);

    std::string xl_id;
    {
        Run run{folder.paths};
        CHECK(!run.report.printer_configs_error.empty());
        REQUIRE(!run.report.printer_configs_copy.empty());
        CHECK(
            read_text(folder.printer_configs_file().parent_path() / run.report.printer_configs_copy)
            == damaged
        );

        // The printers start from the vendor templates.
        xl_id = run.config_id_of_template("xl-5t");
        CHECK(!xl_id.empty());
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    Run restarted{folder.paths};
    CHECK(restarted.report.empty());
    CHECK(restarted.config_id_of_template("xl-5t") == xl_id);
}

TEST_CASE(
    "Stored printer configurations which cannot be used stay stored unchanged",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    {
        Run run{folder.paths};
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    // A configuration of a vendor which is not installed, with a member this version does not
    // know, one which cannot be read, and the configuration of the XL 1T template removed.
    ordered_json json     = read_json(folder.printer_configs_file());
    ordered_json& entries = json["printer_configs"];
    std::string removed_xl_id;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        if (it->value("template_id", "") == "xl-1t") {
            removed_xl_id = it->at("config_id").get<std::string>();
            entries.erase(it);
            break;
        }
    }
    REQUIRE(!removed_xl_id.empty());
    ordered_json unknown_vendor               = entries.at(0);
    unknown_vendor["vendor_id"]               = "VendorNotInstalled";
    unknown_vendor["config_id"]               = "config-of-vendor-not-installed";
    unknown_vendor["config_name"]             = "Printer of a vendor not installed";
    unknown_vendor["member_of_newer_version"] = {{"anything", true}};
    entries.push_back(unknown_vendor);
    const ordered_json unreadable = {{"config_name", "Unreadable printer"}, {"tools", 5}};
    entries.push_back(unreadable);
    write_text(folder.printer_configs_file(), json.dump(4));

    {
        Run run{folder.paths};
        REQUIRE(run.report.not_loaded_printer_configs.size() == 2);
        std::set<std::string> names;
        for (const IO::NotLoadedPrinterConfig& entry : run.report.not_loaded_printer_configs) {
            names.insert(entry.name);
            CHECK(!entry.reason.empty());
        }
        CHECK(
            names
            == std::set<std::string>{"Printer of a vendor not installed", "Unreadable printer"}
        );
        CHECK(!run.printer_configs().contains("config-of-vendor-not-installed"));

        // A template without a stored configuration gets a new one, which is stored.
        const std::string xl_id = run.config_id_of_template("xl-1t");
        CHECK(!xl_id.empty());
        CHECK(xl_id != removed_xl_id);

        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
        ordered_json saved = read_json(folder.printer_configs_file());
        CHECK(config_entry(saved, xl_id).value("template_id", "") == "xl-1t");
    }

    // The entries which were not used are written back as they were.
    const ordered_json saved = read_json(folder.printer_configs_file());
    CHECK(std::ranges::count(saved.at("printer_configs"), unknown_vendor) == 1);
    CHECK(std::ranges::count(saved.at("printer_configs"), unreadable) == 1);
}

TEST_CASE(
    "A printer configuration without printer presets is not stored",
    "[PresetStatePersistence]"
)
{
    // The XL templates of this bundle have no printer presets: a stored configuration of them
    // would not be used after a restart.
    DataFolder folder{Tests::get_datadir()};
    {
        Run run{folder.paths};
        REQUIRE(!run.config_id_of_template("xl-2t").empty());
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::string stored = read_text(folder.printer_configs_file());
    const ordered_json json  = ordered_json::parse(stored);
    CHECK(!json.at("printer_configs").empty());
    CHECK(
        std::ranges::none_of(
            json.at("printer_configs"),
            [](const ordered_json& entry)
            { return entry.value("template_id", "").starts_with("xl-"); }
        )
    );

    // A restart makes them from the templates again, and stores nothing new.
    Run restarted{folder.paths};
    CHECK(restarted.report.empty());
    CHECK(!restarted.config_id_of_template("xl-2t").empty());
    REQUIRE(restarted.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    CHECK(read_text(folder.printer_configs_file()) == stored);
}

TEST_CASE(
    "An instance which changes nothing writes nothing, and keeps what another one stored",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl5_id;
    std::string xl2_id;
    {
        Run run{folder.paths};
        xl5_id = run.config_id_of_template("xl-5t");
        xl2_id = run.config_id_of_template("xl-2t");
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    Run idle{folder.paths};

    // Meanwhile another instance changes the fifth nozzle of the XL 5T and the selection.
    ordered_json json                                    = read_json(folder.printer_configs_file());
    config_entry(json, xl5_id).at("tools").at("4")["id"] = "0.6";
    const std::string other_configs                      = json.dump(4);
    write_text(folder.printer_configs_file(), other_configs);
    const std::string other_selection = "{\"version\": 1, \"from\": \"another instance\"}";
    write_text(folder.selection_file(), other_selection);

    REQUIRE(idle.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    CHECK(read_text(folder.printer_configs_file()) == other_configs);
    CHECK(read_text(folder.selection_file()) == other_selection);

    // A change of another printer is written next to the change of the other instance.
    idle.presets().select_printer_config(xl2_id);
    REQUIRE(idle.presets().select_printer_tool_item(1, "0.6"));
    REQUIRE(idle.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
    CHECK(config_entry(json, xl2_id).at("tools").at("1").at("id") == "0.6");
}

TEST_CASE(
    "Two instances which store at the same time keep each other's changes",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl5_id;
    std::string xl2_id;
    {
        Run run{folder.paths};
        xl5_id = run.config_id_of_template("xl-5t");
        xl2_id = run.config_id_of_template("xl-2t");
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    // Each instance changes a nozzle of another printer.
    Run first{folder.paths};
    Run second{folder.paths, std::nullopt, false, true};
    first.presets().select_printer_config(xl5_id);
    REQUIRE(first.presets().select_printer_tool_item(4, "0.6"));
    second.presets().select_printer_config(xl2_id);
    REQUIRE(second.presets().select_printer_tool_item(1, "0.6"));

    // The second instance stores while the first one has read the file of the printer
    // configurations and is about to replace it.
    bool second_stored_in_between = false;
    {
        Tests::BeforeReplaceScope hook{
            folder.printer_configs_file(),
            [&]()
            {
                if (second_stored_in_between) {
                    return;
                }
                second_stored_in_between = true;
                // It may also find the files busy and keep its change for its next call.
                second.presets().save_user_preset_state();
            }
        };
        REQUIRE(first.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    REQUIRE(second_stored_in_between);
    // The periodic save of the second instance.
    REQUIRE(second.presets().save_user_preset_state() == PresetStateSaveResult::Saved);

    ordered_json json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
    CHECK(config_entry(json, xl2_id).at("tools").at("1").at("id") == "0.6");
}

TEST_CASE(
    "A store which finds the files locked keeps the change for the next call",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl5_id;
    {
        Run run{folder.paths};
        xl5_id = run.config_id_of_template("xl-5t");
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::string stored_configs   = read_text(folder.printer_configs_file());
    const std::string stored_selection = read_text(folder.selection_file());

    Run run{folder.paths};
    run.presets().select_printer_config(xl5_id);
    REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));

    // Another instance holds the lock and does not finish (it hangs).
    std::optional<tl::expected<Slic3r::Biz::Utils::FileLock, std::error_code>> other =
        Slic3r::Biz::Utils::FileLock::
            acquire(folder.printer_configs_file().string() + ".lock", std::chrono::seconds{0});
    REQUIRE(other->has_value());
    const auto start = std::chrono::steady_clock::now();
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
    CHECK(read_text(folder.printer_configs_file()) == stored_configs);
    CHECK(read_text(folder.selection_file()) == stored_selection);

    // The other instance goes on, or ends: the next call stores the change and the selection.
    other.reset();
    REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    ordered_json json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
    CHECK(read_text(folder.selection_file()) != stored_selection);
}

#ifndef _WIN32
TEST_CASE(
    "Two profiles which link the same printer configurations keep each other's changes",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl5_id;
    std::string xl2_id;
    {
        Run run{folder.paths};
        xl5_id = run.config_id_of_template("xl-5t");
        xl2_id = run.config_id_of_template("xl-2t");
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    // Another profile, whose file of the printer configurations is a link to the one of the first.
    IO::BundlePaths other_profile  = folder.paths;
    other_profile.user_config_path = (folder.root / "other-configs").string();
    fs::create_directories(other_profile.user_config_path);
    fs::create_symlink(
        folder.printer_configs_file(),
        fs::path{other_profile.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME
    );

    Run first{folder.paths};
    Run second{other_profile, std::nullopt, false, true};
    first.presets().select_printer_config(xl5_id);
    REQUIRE(first.presets().select_printer_tool_item(4, "0.6"));
    second.presets().select_printer_config(xl2_id);
    REQUIRE(second.presets().select_printer_tool_item(1, "0.6"));

    // The second instance stores while the first one has read the file of the printer
    // configurations and is about to replace it.
    bool second_stored_in_between = false;
    {
        Tests::BeforeReplaceScope hook{
            folder.printer_configs_file(),
            [&]()
            {
                if (second_stored_in_between) {
                    return;
                }
                second_stored_in_between = true;
                // It may also find the files busy and keep its change for its next call.
                second.presets().save_user_preset_state();
            }
        };
        REQUIRE(first.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    REQUIRE(second_stored_in_between);
    // The periodic save of the second instance.
    REQUIRE(second.presets().save_user_preset_state() == PresetStateSaveResult::Saved);

    CHECK(fs::is_symlink(
        fs::path{other_profile.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME
    ));
    ordered_json json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
    CHECK(config_entry(json, xl2_id).at("tools").at("1").at("id") == "0.6");
}
#endif

TEST_CASE(
    "A store which cannot lock the files writes them only without lock support",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl5_id;
    {
        Run run{folder.paths};
        xl5_id = run.config_id_of_template("xl-5t");
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::string stored_configs   = read_text(folder.printer_configs_file());
    const std::string stored_selection = read_text(folder.selection_file());

    Run run{folder.paths};
    run.presets().select_printer_config(xl5_id);
    REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));

    SECTION("A network share reports the lock of another instance as an error")
    {
        const tl::expected<Slic3r::Biz::Utils::FileLock, std::error_code> other =
            Slic3r::Biz::Utils::FileLock::
                acquire(folder.printer_configs_file().string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        bool first_attempt = true;
        const Tests::LockAttemptScope hook{
            [&]()
            {
                const bool first = std::exchange(first_attempt, false);
                return first ? Tests::LockError::held_elsewhere : 0;
            }
        };
        CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
        CHECK(read_text(folder.printer_configs_file()) == stored_configs);
        CHECK(read_text(folder.selection_file()) == stored_selection);
    }

    SECTION("Another error")
    {
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::other; }};
        CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
        CHECK(read_text(folder.printer_configs_file()) == stored_configs);
        CHECK(read_text(folder.selection_file()) == stored_selection);
    }

#ifndef _WIN32
    SECTION("No free lock record while another instance holds the lock")
    {
        const tl::expected<Slic3r::Biz::Utils::FileLock, std::error_code> other =
            Slic3r::Biz::Utils::FileLock::
                acquire(folder.printer_configs_file().string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::no_lock_resources; }};
        CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
        CHECK(read_text(folder.printer_configs_file()) == stored_configs);
        CHECK(read_text(folder.selection_file()) == stored_selection);
    }
#endif

    SECTION("No lock support reported by opening the lock file: not stored")
    {
        const Tests::LockAttemptScope hook{
            []() { return Tests::LockError::unsupported; },
            Tests::LockAttemptScope::Operation::Open
        };
        CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
        CHECK(read_text(folder.printer_configs_file()) == stored_configs);
        CHECK(read_text(folder.selection_file()) == stored_selection);
    }

    SECTION("No lock support reported by following the link: not stored")
    {
        // The file to lock is unknown, whatever the error. Only the first check fails: the write
        // itself, which follows the link again, would succeed.
        bool first_check = true;
        const Tests::LockAttemptScope hook{
            [&]() { return std::exchange(first_check, false) ? Tests::LockError::unsupported : 0; },
            Tests::LockAttemptScope::Operation::ResolveLink
        };
        CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
        CHECK(read_text(folder.printer_configs_file()) == stored_configs);
        CHECK(read_text(folder.selection_file()) == stored_selection);
    }

    SECTION("A file system without locks: stored without the lock")
    {
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::unsupported; }};
        CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
        CHECK(read_text(folder.printer_configs_file()) != stored_configs);
    }

    // The next call which gets the lock stores the change and the selection.
    REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    ordered_json json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
    CHECK(read_text(folder.selection_file()) != stored_selection);
}

TEST_CASE(
    "The last store of the printer configurations waits longer for another instance",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl5_id;
    {
        Run run{folder.paths};
        xl5_id = run.config_id_of_template("xl-5t");
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    Run run{folder.paths};
    run.presets().select_printer_config(xl5_id);
    REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));

    // Another instance stores slowly: it holds the lock for longer than a periodic store waits,
    // but releases it within the wait of the last store.
    std::optional<tl::expected<Slic3r::Biz::Utils::FileLock, std::error_code>> other =
        Slic3r::Biz::Utils::FileLock::
            acquire(folder.printer_configs_file().string() + ".lock", std::chrono::seconds{0});
    REQUIRE(other->has_value());
    std::thread other_instance{[&other]()
                               {
                                   std::this_thread::sleep_for(std::chrono::milliseconds{1500});
                                   other.reset();
                               }};
    // As when the application closes.
    const auto start = std::chrono::steady_clock::now();
    const PresetStateSaveResult result =
        run.presets().save_user_preset_state(Slic3r::Biz::Utils::SaveAttempt::Final);
    const auto duration = std::chrono::steady_clock::now() - start;
    other_instance.join();
    CHECK(result == PresetStateSaveResult::Saved);
    CHECK(duration < std::chrono::seconds{5});
    ordered_json json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
}

TEST_CASE("The files of a newer version are read, but not written", "[PresetStatePersistence]")
{
    DataFolder folder;
    store_selection(
        folder,
        [](ordered_json& json)
        {
            json["version"]                 = 2;
            json["member_of_newer_version"] = 1;
        }
    );
    ordered_json configs               = read_json(folder.printer_configs_file());
    configs["version"]                 = 2;
    configs["member_of_newer_version"] = 1;
    write_text(folder.printer_configs_file(), configs.dump(4));
    const std::string stored_configs   = read_text(folder.printer_configs_file());
    const std::string stored_selection = read_text(folder.selection_file());

    Run run{folder.paths};
    CHECK(run.report.empty());
    CHECK(run.report.printer_config_restored);

    // Changes of this version are not stored over what a newer version stored.
    const std::string xl2_id = run.config_id_of_template("xl-2t");
    run.presets().select_printer_config(xl2_id);
    REQUIRE(run.presets().select_printer_tool_item(1, "0.6"));
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::NewerVersion);
    CHECK(read_text(folder.printer_configs_file()) == stored_configs);
    CHECK(read_text(folder.selection_file()) == stored_selection);
}

TEST_CASE(
    "A selection is not stored before its printer configuration is",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    // A file of printer configurations which can be neither read nor copied nor written.
    fs::create_directories(folder.printer_configs_file());

    Run run{folder.paths};
    CHECK(!run.report.printer_configs_error.empty());
    CHECK(run.report.printer_configs_copy.empty());
    select_non_default_presets(run);
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
    // It would select a printer which does not exist after a restart.
    CHECK(!fs::exists(folder.selection_file()));
}

TEST_CASE(
    "The selection file of a newer version is read for what this version knows",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    const IO::StoredPresetSelection selection{
        .printer_config = {.id = "config", .name = "Printer"},
        .printer        = {.id = "printer", .name = "Printer preset"},
        .print          = {.id = "print", .name = "Print preset"},
        .tool_prints    = {{.id = "tool", .name = "Tool preset"}},
        .materials      = {{.id = "material", .name = "Material preset"}},
    };
    ordered_json json = ordered_json::parse(IO::serialize_preset_selection(selection));
    json["version"]   = 2;
    json["member_of_newer_version"]  = {{"anything", true}};
    json["print"]["member_of_newer"] = 1;
    write_text(folder.selection_file(), json.dump());

    const auto loaded = IO::load_preset_selection(folder.selection_file());
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->has_value());
    CHECK(**loaded == selection);
    CHECK(IO::check_stored_file(folder.selection_file()) == IO::StoredFileError::NewerVersion);
    // A version which does not fit 32 bits is not read as a smaller one.
    json["version"] = std::uint64_t{1} << 32 | 1;
    write_text(folder.selection_file(), json.dump());
    CHECK(IO::check_stored_file(folder.selection_file()) == IO::StoredFileError::NewerVersion);

    for (const char* content : {"", "[]", "{}", "{\"version\": \"1\"}", "{\"version\": 1}"}) {
        write_text(folder.selection_file(), content);
        CHECK(!IO::load_preset_selection(folder.selection_file()).has_value());
    }
    fs::remove(folder.selection_file());
    const auto missing = IO::load_preset_selection(folder.selection_file());
    REQUIRE(missing.has_value());
    CHECK(!missing->has_value());
    CHECK(!IO::check_stored_file(folder.selection_file()).has_value());
}

TEST_CASE(
    "A printer preset without print presets of a stored printer configuration cannot be selected",
    "[PresetStatePersistence]"
)
{
    DataFolder folder{Tests::get_datadir()};
    std::string config_id;
    {
        Run run{folder.paths};
        config_id = run.default_config_id;
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
        ordered_json stored = read_json(folder.printer_configs_file());
        REQUIRE(config_entry(stored, config_id).value("template_id", "") == "c1-default");
    }

    // A preset update adds a printer preset of the CORE One which no print preset is for.
    TemporaryFolder update;
    IO::BundlePaths updated = folder.paths;
    updated.app_bundle_path =
        (profiles_with_printer_preset_without_prints(update.path) / "presets").string();

    // The start selects a printer preset of the stored configuration before the selection is
    // restored: it must not be that one.
    Run restarted{updated};
    REQUIRE(restarted.printer_configs().contains(config_id));
    CHECK(restarted.default_config_id == config_id);
    const auto& evaluated = restarted.workbench.preset_bundle().evaluated_presets.at(config_id);
    CHECK(!evaluated.empty());
    CHECK(
        std::ranges::none_of(
            evaluated,
            [](const Slic3r::Domain::Preset::EvaluatedPrinterPreset& epp)
            { return epp.preset.name == "A Prusa CORE One without prints"; }
        )
    );
    const PresetItemObservableList& printers = restarted.presets().printer_presets();
    for (size_t i = 0; i < printers.items().size(); ++i) {
        CHECK(printers.items().at(i).name != "A Prusa CORE One without prints");
    }
    CHECK(!restarted.presets().selected_preset_ids().print_id.empty());
}

TEST_CASE(
    "A configuration which replaces a stored one that cannot be used is stored with its changes",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string stored_id;
    {
        Run run{folder.paths};
        stored_id = run.config_id_of_template("xl-5t");
        REQUIRE(!stored_id.empty());
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    // After a preset update, no printer preset is for the nozzle of its fifth tool.
    ordered_json json  = read_json(folder.printer_configs_file());
    ordered_json& tool = config_entry(json, stored_id).at("tools").at("4");
    tool["id"]         = "0.9";
    tool["name"]       = "0.9";
    if (tool.contains("features") && tool["features"].contains("nozzle_diameter")) {
        tool["features"]["nozzle_diameter"] = 0.9;
    }
    write_text(folder.printer_configs_file(), json.dump(4));
    const ordered_json unusable = config_entry(json, stored_id);

    std::string new_id;
    {
        Run run{folder.paths};
        CHECK(!run.printer_configs().contains(stored_id));
        CHECK(!run.report.not_loaded_printer_configs.empty());
        new_id = run.config_id_of_template("xl-5t");
        REQUIRE(!new_id.empty());
        CHECK(new_id != stored_id);

        // Selected and changed before it is stored for the first time.
        run.presets().select_printer_config(new_id);
        REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));
        REQUIRE(run.presets().selected_preset_ids().hw_config_id == new_id);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);

        ordered_json saved = read_json(folder.printer_configs_file());
        CHECK(config_entry(saved, new_id).at("tools").at("4").at("id") == "0.6");
        CHECK(config_entry(saved, stored_id) == unusable);
    }

    Run restarted{folder.paths};
    CHECK(restarted.report.printer_config_restored);
    CHECK(restarted.report.not_restored_presets.empty());
    CHECK(restarted.presets().selected_preset_ids().hw_config_id == new_id);
    REQUIRE(restarted.printer_configs().contains(new_id));
    CHECK(restarted.printer_configs().at(new_id).tools.at(4).id == "0.6");
    CHECK(restarted.config_id_of_template("xl-5t") == new_id);
}

TEST_CASE(
    "A selection is not stored while its printer configuration as it is now is not",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl_id;
    {
        Run run{folder.paths};
        xl_id = run.config_id_of_template("xl-5t");
        run.presets().select_printer_config(xl_id);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::string stored_selection = read_text(folder.selection_file());

    Run run{folder.paths};
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
    // The file of the printer configurations cannot be written any more.
    fs::remove(folder.printer_configs_file());
    fs::create_directories(folder.printer_configs_file());

    // The selected printer configuration changes in place, and so does the selection.
    REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
    run.presets().select_print_preset(
        other_item_id(run.presets().print_presets(), run.presets().selected_preset_ids().print_id)
    );
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
    // A restart would restore it with the old nozzle of the fifth tool.
    CHECK(read_text(folder.selection_file()) == stored_selection);
}

TEST_CASE(
    "A selection file of a newer version which this version cannot read is not written",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    // A newer version stores the materials differently.
    store_selection(
        folder,
        [](ordered_json& json)
        {
            json["version"]        = 2;
            json["material_slots"] = json.at("materials");
            json.erase("materials");
        }
    );
    const std::string stored_selection = read_text(folder.selection_file());

    Run run{folder.paths};
    CHECK(!run.report.selection_error.empty());
    CHECK(
        IO::check_preset_selection_file(folder.selection_file())
        == IO::StoredFileError::NewerVersion
    );

    run.presets().select_printer_config(run.config_id_of_template("xl-2t"));
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::NewerVersion);
    CHECK(read_text(folder.selection_file()) == stored_selection);
    CHECK(files_starting_with(
              folder.selection_file().parent_path(),
              std::string{IO::PRESET_SELECTION_FILE_NAME} + ".damaged-"
    )
              .empty());
}

TEST_CASE(
    "A selection is not stored for a printer configuration which another instance changed",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl_id;
    Slic3r::Domain::Preset::HwPrinterConfig changed_by_other;
    {
        Run run{folder.paths};
        xl_id = run.config_id_of_template("xl-5t");
        run.presets().select_printer_config(xl_id);
        // The configuration as the other instance stores it below: with a 0.6 mm fifth nozzle.
        REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));
        REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
        changed_by_other = run.printer_configs().at(xl_id);
        REQUIRE(run.presets().select_printer_tool_item(4, "0.4"));
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    Run stale{folder.paths};
    REQUIRE(stale.presets().selected_preset_ids().hw_config_id == xl_id);
    REQUIRE(stale.printer_configs().at(xl_id).tools.at(4).id == "0.4");

    // Meanwhile the other instance stores its nozzle change and its selection, as it writes them.
    const auto configs =
        IO::update_user_printer_configs(folder.printer_configs_file(), {changed_by_other}, false);
    REQUIRE(configs.has_value());
    write_text(folder.printer_configs_file(), *configs);
    const std::string other_selection = read_text(folder.selection_file()) + " ";
    write_text(folder.selection_file(), other_selection);

    // This instance, still with the 0.4 mm nozzle, selects another print preset.
    stale.presets().select_print_preset(other_item_id(
        stale.presets().print_presets(),
        stale.presets().selected_preset_ids().print_id
    ));
    CHECK(stale.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
    CHECK(read_text(folder.printer_configs_file()) == *configs);
    CHECK(read_text(folder.selection_file()) == other_selection);
}

TEST_CASE(
    "A selection is not stored while the change of its printer configuration cannot be written",
    "[PresetStatePersistence]"
)
{
#ifndef _WIN32
    if (::geteuid() == 0) {
        SKIP("The superuser may write any file.");
    }
#endif
    DataFolder folder;
    std::string xl_id;
    {
        Run run{folder.paths};
        xl_id = run.config_id_of_template("xl-5t");
        run.presets().select_printer_config(xl_id);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    const std::string stored_configs   = read_text(folder.printer_configs_file());
    const std::string stored_selection = read_text(folder.selection_file());

    Run run{folder.paths};
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
    // Read-only: it can be read, but it is not replaced.
    fs::permissions(folder.printer_configs_file(), fs::owner_read);

    REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
    run.presets().select_print_preset(
        other_item_id(run.presets().print_presets(), run.presets().selected_preset_ids().print_id)
    );
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Failed);
    CHECK(read_text(folder.printer_configs_file()) == stored_configs);
    // A restart would restore it with the old nozzle of the fifth tool.
    CHECK(read_text(folder.selection_file()) == stored_selection);
    fs::permissions(folder.printer_configs_file(), fs::owner_read | fs::owner_write);
}

TEST_CASE(
    "A stored printer configuration is compared without the order of the members of its objects",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    Slic3r::Domain::Preset::HwPrinterConfig config;
    {
        Run run{folder.paths};
        config = run.printer_configs().at(run.config_id_of_template("xl-5t"));
    }
    const fs::path path = folder.printer_configs_file();
    fs::remove(path);
    const auto written = IO::update_user_printer_configs(path, {config}, false);
    REQUIRE(written.has_value());

    // Another copy of the configuration may serialize its objects (e.g. the features of the
    // printer) in another order.
    ordered_json json        = ordered_json::parse(*written);
    ordered_json& entry      = json.at("printer_configs").at(0);
    const ordered_json other = reversed_members(entry);
    REQUIRE(other.dump() != entry.dump());
    REQUIRE(other.at("tools").dump() != entry.at("tools").dump());
    entry = other;
    write_text(path, json.dump(4));

    const std::string expected = IO::printer_config_json(config);
    const auto stored          = [&path, &config]()
    {
        const auto entry = IO::stored_printer_config_json(path, config.id);
        REQUIRE(entry.has_value());
        REQUIRE(entry->has_value());
        return **entry;
    };
    CHECK(stored() == expected);
    const auto loaded = IO::load_user_printer_configs(path);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->configs_json.size() == 1);
    CHECK(loaded->configs_json[0] == expected);

    // A different value is still a difference, also in a nested object.
    entry.at("tools").at("4")["id"] = "0.9";
    write_text(path, json.dump(4));
    CHECK(stored() != expected);
}

TEST_CASE(
    "A stored printer configuration of the earlier layout is found by its id",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    std::string xl_id;
    {
        Run run{folder.paths};
        xl_id = run.config_id_of_template("xl-5t");
        run.presets().select_printer_config(xl_id);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    // Written until 2025-09 with "id" and "name", which the loader still reads.
    ordered_json json   = read_json(folder.printer_configs_file());
    ordered_json& entry = config_entry(json, xl_id);
    entry["id"]         = entry.at("config_id");
    entry["name"]       = entry.at("config_name");
    entry.erase("config_id");
    entry.erase("config_name");
    write_text(folder.printer_configs_file(), json.dump(4));

    Run run{folder.paths};
    REQUIRE(run.report.empty());
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);

    // The selection is stored for it.
    const std::string print_id =
        other_item_id(run.presets().print_presets(), run.presets().selected_preset_ids().print_id);
    run.presets().select_print_preset(print_id);
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    CHECK(read_json(folder.selection_file()).at("print").at("id") == print_id);

    // A change replaces the entry instead of adding another one with the same id.
    REQUIRE(run.presets().select_printer_tool_item(4, "0.6"));
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl_id);
    CHECK(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    const ordered_json saved = read_json(folder.printer_configs_file());
    CHECK(
        std::ranges::count_if(
            saved.at("printer_configs"),
            [&xl_id](const ordered_json& stored)
            { return stored.value("config_id", stored.value("id", "")) == xl_id; }
        )
        == 1
    );
}

namespace {

/** @brief The desktop application without a favorite printer. */
const std::function<FavoritePrinter()> no_favorite_printer = [] { return FavoritePrinter{}; };

/**
 * @brief Selects a printer which is not the default one, and a print preset, tool print presets
 * (where a tool has another one) and material presets which are not the defaults of that printer.
 */
SelectedPresetIds select_last_presets(Run& run)
{
    select_non_default_presets(run);
    PresetInteractor& presets        = run.presets();
    const SelectedPresetIds selected = presets.selected_preset_ids();
    REQUIRE(presets.tool_presets().size() == 5);
    for (size_t i = 0; i < presets.tool_presets().size(); ++i) {
        const std::string tool_id =
            other_item_id(presets.tool_presets().at(i), selected.tool_ids.at(i));
        if (!tool_id.empty()) {
            presets.select_tool_print_preset(i, tool_id);
        }
    }
    const std::string material_id =
        other_item_id(presets.material_presets().at(4), selected.material_ids.at(4));
    REQUIRE(!material_id.empty());
    presets.select_material_preset(4, material_id);

    const SelectedPresetIds last = presets.selected_preset_ids();
    REQUIRE(last.material_ids.at(4) == material_id);
    return last;
}

void check_selection(const SelectedPresetIds& actual, const SelectedPresetIds& expected)
{
    CHECK(actual.hw_config_id == expected.hw_config_id);
    CHECK(actual.printer_id == expected.printer_id);
    CHECK(actual.print_id == expected.print_id);
    CHECK(actual.tool_ids == expected.tool_ids);
    CHECK(actual.material_ids == expected.material_ids);
}

double brim_width(Run& run)
{
    const auto* item =
        run.presets().selected_printer_preset().print.config_box().items.find("brim_width");
    REQUIRE(item != nullptr);
    return item->value().get<double>();
}

bool is_core_one(Run& run)
{
    return run.printer_configs()
        .at(run.presets().selected_preset_ids().hw_config_id)
        .name.starts_with("Prusa CORE One");
}

/** @brief The selection of the first config container of the project @p project_id. */
SelectedPresetIds project_selection(Run& run, Slic3r::Domain::SelectionId project_id)
{
    const Slic3r::Domain::Preset::SelectedPreset& selected =
        run.workbench.project(project_id).config_containers().front()->selected_preset();
    SelectedPresetIds ids{
        .hw_config_id = selected.hw_config.id,
        .printer_id   = selected.printer.id,
        .print_id     = selected.print.id
    };
    for (const auto& tool : selected.tools) {
        ids.tool_ids.push_back(tool.id);
    }
    for (const auto& material : selected.materials) {
        ids.material_ids.push_back(material.id);
    }
    return ids;
}

/** @brief Writes a model file into @p folder. */
fs::path write_model(const DataFolder& folder)
{
    namespace FileOpen   = Slic3r::Biz::FileOpen;
    const fs::path model = folder.root / "model.stl";
    fs::create_directories(folder.root);
    FileOpen::Tests::write_file(model, FileOpen::Tests::make_stl_bytes());
    return model;
}

/** @brief Imports @p model as the application does, into a new project or the active one. */
void import_model(Run& run, const fs::path& model, bool to_new_project)
{
    namespace FileOpen = Slic3r::Biz::FileOpen;
    std::optional<FileOpen::FileLoadResult> result;
    FileOpen::OpenFilesOptions options;
    options.new_project = to_new_project;
    run.project_interactor.file_opening_interactor()
        .open({model}, options, [&result](FileOpen::FileLoadResult loaded) { result = loaded; });
    REQUIRE(
        ::Tests::dispatch_until(run.main_thread_dispatcher, [&] { return result.has_value(); })
    );
    REQUIRE(*result == FileOpen::FileLoadResult::Loaded);
}

/** @brief Selects the project @p project_id when a project was loaded, as a listener may. */
struct SelectProjectWhenLoaded : Slic3r::Biz::IProjectsChangedListener
{
    Run& run;
    Slic3r::Domain::SelectionId project_id;

    SelectProjectWhenLoaded(Run& run, Slic3r::Domain::SelectionId project_id) :
        run{run},
        project_id{project_id}
    {
        run.project_interactor.add_listener<Slic3r::Biz::IProjectsChangedListener>(this);
    }

    ~SelectProjectWhenLoaded() override
    {
        run.project_interactor.remove_listener<Slic3r::Biz::IProjectsChangedListener>(this);
    }

    void on_project_loaded(Slic3r::Domain::SelectionId) override
    {
        run.project_interactor.select_project(project_id);
    }
};

} // namespace

TEST_CASE(
    "A new project starts with the printer and the presets of the active project",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    Run run{folder.paths, no_favorite_printer};
    const SelectedPresetIds last = select_last_presets(run);
    const auto first_project     = run.project_interactor.selected_project_id();

    // The "+" next to the project tabs and the New project command.
    const auto new_project = run.project_interactor.new_project();
    REQUIRE(new_project != first_project);
    REQUIRE(run.project_interactor.selected_project_id() == new_project);
    check_selection(run.presets().selected_preset_ids(), last);

    // The projects do not share their selection.
    const std::string print_id =
        other_item_id(run.presets().print_presets(), run.presets().selected_preset_ids().print_id);
    run.presets().select_print_preset(print_id);
    run.project_interactor.select_project(first_project);
    check_selection(run.presets().selected_preset_ids(), last);
}

TEST_CASE(
    "Closing the last project makes a new one with the printer and the presets it had",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    Run run{folder.paths, no_favorite_printer};
    const SelectedPresetIds last = select_last_presets(run);
    const auto closed            = run.project_interactor.selected_project_id();

    run.project_interactor.remove_project(closed);
    REQUIRE(run.workbench.projects().size() == 1);
    REQUIRE(run.project_interactor.selected_project_id() != closed);
    check_selection(run.presets().selected_preset_ids(), last);
}

TEST_CASE(
    "Models imported into a new project get the printer and the presets of the active project",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path model = write_model(folder);
    Run run{folder.paths, no_favorite_printer, true};
    const SelectedPresetIds last = select_last_presets(run);
    // Into the empty project, then into a new one.
    import_model(run, model, true);
    const auto first_project = run.project_interactor.selected_project_id();
    REQUIRE(!run.project_interactor.selected_project_is_empty());
    import_model(run, model, true);

    REQUIRE(run.project_interactor.selected_project_id() != first_project);
    check_selection(run.presets().selected_preset_ids(), last);
}

TEST_CASE(
    "A new project gets the presets as they are saved, not their unsaved changes",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    Run run{folder.paths, no_favorite_printer};
    const SelectedPresetIds last = select_last_presets(run);
    const double saved_brim      = brim_width(run);
    run.presets().set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [saved_brim](auto& item) { item.set(saved_brim + 3.0); }
    );
    REQUIRE(brim_width(run) == saved_brim + 3.0);

    run.project_interactor.new_project();
    check_selection(run.presets().selected_preset_ids(), last);
    CHECK(brim_width(run) == saved_brim);
}

TEST_CASE(
    "Without a last selection, a new project starts with the favorite printer preset, otherwise "
    "with the default printer",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    SelectedPresetIds default_ids;
    std::string xl_printer_id;
    {
        // Stores nothing.
        Run run{folder.paths};
        REQUIRE(is_core_one(run));
        default_ids = run.presets().selected_preset_ids();
        run.presets().select_printer_config(run.config_id_of_template("xl-5t"));
        xl_printer_id = run.presets().selected_preset_ids().printer_id;
        REQUIRE(xl_printer_id != default_ids.printer_id);
    }
    {
        Run run{folder.paths, [&default_ids] { return FavoritePrinter{default_ids.printer_id}; }};
        // Without a stored file, the printer configurations get new ids in each run.
        CHECK(is_core_one(run));
        CHECK(run.presets().selected_preset_ids().printer_id == default_ids.printer_id);
    }
    {
        // A favorite of another printer configuration than the default one.
        Run run{folder.paths, [&xl_printer_id] { return FavoritePrinter{xl_printer_id}; }};
        const SelectedPresetIds selected = run.presets().selected_preset_ids();
        CHECK(selected.printer_id == xl_printer_id);
        CHECK(
            run.printer_configs()
                .at(selected.hw_config_id)
                .template_id.value_or("")
                .starts_with("xl")
        );
    }
    for (const std::string& favorite : {std::string{}, std::string{"no-such"}}) {
        Run run{folder.paths, [&favorite] { return FavoritePrinter{favorite}; }};
        // Without a stored file, the printer configurations get new ids in each run.
        CHECK(is_core_one(run));
        CHECK(run.presets().selected_preset_ids().printer_id == default_ids.printer_id);
    }
}

// Fork issue #222: a favorite of a deleted user printer preset stays in the settings, it must not
// hide the next favorite.
TEST_CASE(
    "A favorite printer preset which does not exist is skipped",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    Run run{folder.paths};
    const std::string xl_id = run.config_id_of_template("xl-5t");
    REQUIRE(!xl_id.empty());
    run.presets().select_printer_config(xl_id);
    const std::string xl_printer_id = run.presets().selected_preset_ids().printer_id;
    run.presets().keep_last_selection_for_new_projects(
        std::function<std::vector<FavoritePrinter>()>{
            [&xl_printer_id]
            {
                return std::vector<FavoritePrinter>{
                    FavoritePrinter{"0-a-deleted-user-preset"},
                    FavoritePrinter{xl_printer_id}
                };
            }
        }
    );
    Slic3r::Domain::ConfigContainer config_container;
    run.presets().initialize_config_container_of_new_project(config_container, std::nullopt);
    CHECK(config_container.selected_preset().printer.id == xl_printer_id);
}

TEST_CASE(
    "After a new project, the next start keeps the printer and the presets",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    // A selection on disk, then another one in the project, which a new project gets before the
    // next save.
    const SelectedPresetIds stored = store_selection(folder, [](ordered_json&) {});
    SelectedPresetIds last;
    {
        Run run{folder.paths, no_favorite_printer};
        REQUIRE(run.report.printer_config_restored);
        PresetInteractor& presets = run.presets();
        presets.select_print_preset(other_item_id(presets.print_presets(), stored.print_id));
        const std::string material_id = other_item_id(
            presets.material_presets().at(4),
            presets.selected_preset_ids().material_ids.at(4)
        );
        REQUIRE(!material_id.empty());
        presets.select_material_preset(4, material_id);
        last = presets.selected_preset_ids();
        REQUIRE(last.hw_config_id == stored.hw_config_id);
        REQUIRE(last.print_id != stored.print_id);
        REQUIRE(last.material_ids != stored.material_ids);
        run.project_interactor.new_project();
        check_selection(run.presets().selected_preset_ids(), last);
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    Run restarted{folder.paths};
    check_selection(restarted.presets().selected_preset_ids(), last);
}

TEST_CASE(
    "Without the rule of the desktop application, a new project starts with the default printer",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    Run run{folder.paths};
    select_last_presets(run);
    run.project_interactor.new_project();
    CHECK(is_default_printer(run));
}

TEST_CASE(
    "Undo in a new project keeps the printer and the presets it started with",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path model = write_model(folder);
    Run run{folder.paths, no_favorite_printer, true};
    const SelectedPresetIds last = select_last_presets(run);

    run.project_interactor.new_project();
    REQUIRE(run.project_interactor.selected_project_is_empty());
    check_selection(run.presets().selected_preset_ids(), last);
    import_model(run, model, false);
    REQUIRE(!run.project_interactor.selected_project_is_empty());

    // The import takes its snapshot when the objects are arranged.
    Slic3r::Biz::IUndoProvider& undo = run.project_interactor.undo_provider();
    REQUIRE(
        ::Tests::dispatch_until(run.main_thread_dispatcher, [&] { return undo.is_undo_possible(); })
    );
    undo.select_snapshot(Slic3r::Biz::UndoSnapshotSelection::Prev{});
    CHECK(run.project_interactor.selected_project_is_empty());
    check_selection(run.presets().selected_preset_ids(), last);
}

TEST_CASE(
    "A new project gets the presets of the project it was made from, whatever its listeners "
    "select",
    "[PresetStatePersistence][NewProjectSelection]"
)
{
    DataFolder folder;
    Run run{folder.paths, no_favorite_printer};
    const SelectedPresetIds last = select_last_presets(run);
    const auto first_project     = run.project_interactor.selected_project_id();
    const double saved_brim      = brim_width(run);
    run.presets().set_preset_value(
        Slic3r::Domain::FDMConfigLocation::Print,
        0,
        "brim_width",
        [saved_brim](auto& item) { item.set(saved_brim + 3.0); }
    );

    Slic3r::Domain::SelectionId new_project{};
    {
        // A listener selects the first project again while the new one is loaded.
        SelectProjectWhenLoaded listener{run, first_project};
        new_project = run.project_interactor.new_project();
    }
    REQUIRE(new_project != first_project);
    check_selection(project_selection(run, new_project), last);
    // The first project keeps its selection and its unsaved change.
    REQUIRE(run.project_interactor.selected_project_id() == first_project);
    check_selection(run.presets().selected_preset_ids(), last);
    CHECK(brim_width(run) == saved_brim + 3.0);
}

TEST_CASE("Undo after the start keeps the restored printer and presets", "[PresetStatePersistence]")
{
    DataFolder folder;
    const SelectedPresetIds stored = store_selection(folder, [](ordered_json&) {});
    const fs::path model           = write_model(folder);
    Run run{folder.paths, no_favorite_printer, true};
    REQUIRE(run.report.printer_config_restored);
    REQUIRE(run.report.not_restored_presets.empty());
    check_selection(run.presets().selected_preset_ids(), stored);

    import_model(run, model, false);
    REQUIRE(!run.project_interactor.selected_project_is_empty());
    // The import takes its snapshot when the objects are arranged.
    Slic3r::Biz::IUndoProvider& undo = run.project_interactor.undo_provider();
    REQUIRE(
        ::Tests::dispatch_until(run.main_thread_dispatcher, [&] { return undo.is_undo_possible(); })
    );
    undo.select_snapshot(Slic3r::Biz::UndoSnapshotSelection::Prev{});
    CHECK(run.project_interactor.selected_project_is_empty());
    check_selection(run.presets().selected_preset_ids(), stored);
}

namespace {

/**
 * @brief Ids of the printer configurations in which the printer preset @p printer_id can be
 * selected, the candidates for a favorite printer preset.
 */
std::vector<std::string> configs_with_printer_preset(const Run& run, const std::string& printer_id)
{
    std::vector<std::string> ids;
    for (const auto& [id, presets] : run.workbench.preset_bundle().evaluated_presets) {
        if (run.printer_configs().contains(id)
            && std::ranges::any_of(
                presets,
                [&printer_id](const auto& epp)
                { return epp.preset.id == printer_id && !epp.prints.empty(); }
            ))
        {
            ids.push_back(id);
        }
    }
    return ids;
}

/** @brief The first one of @p ids in the list of printer configurations (by name, then id). */
std::string first_config_by_name(const Run& run, const std::vector<std::string>& ids)
{
    REQUIRE(!ids.empty());
    return *std::ranges::min_element(
        ids,
        [&run](const std::string& lhs, const std::string& rhs)
        {
            const auto& l = run.printer_configs().at(lhs);
            const auto& r = run.printer_configs().at(rhs);
            return std::tie(l.name, l.id) < std::tie(r.name, r.id);
        }
    );
}

/** @brief Selects the printer configuration of the template @p template_id, as it is made. */
std::string select_config_of_template(Run& run, const std::string& template_id)
{
    const std::string id = run.config_id_of_template(template_id);
    REQUIRE(!id.empty());
    run.presets().select_printer_config(id);
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == id);
    return id;
}

/**
 * @brief Saves the active project into the file @p file, as File > Save project as does, then
 * gives the first tool of its printer configuration another nozzle: the file has a printer
 * configuration of its own then.
 */
void save_project_with_own_config(Run& run, const fs::path& file)
{
    fs::create_directories(file.parent_path());
    Slic3r::store_3mf(
        file.string(),
        run.workbench.project(run.project_interactor.selected_project_id())
    );
    REQUIRE(run.presets().select_printer_tool_item(0, "0.6"));
}

/** @brief Opens the project file @p file as another project, which becomes the active one. */
void open_project(Run& run, const fs::path& file)
{
    namespace FileOpen = Slic3r::Biz::FileOpen;
    std::optional<FileOpen::FileLoadResult> result;
    run.project_interactor.file_opening_interactor()
        .open({file}, {}, [&result](FileOpen::FileLoadResult loaded) { result = loaded; });
    REQUIRE(
        ::Tests::dispatch_until(run.main_thread_dispatcher, [&] { return result.has_value(); })
    );
    REQUIRE(*result == FileOpen::FileLoadResult::Loaded);
    REQUIRE(
        run.workbench.project(run.project_interactor.selected_project_id()).loaded_file_path()
        == file
    );
    // A printer configuration of that project only: a new project has no last selection.
    REQUIRE_FALSE(run.printer_configs().contains(run.presets().selected_preset_ids().hw_config_id));
}

} // namespace

TEST_CASE(
    "A favorite printer starts in the printer configuration it was made a favorite in, before the "
    "one used last and the first one by name",
    "[PresetStatePersistence][FavoritePrinterConfig]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    std::string xl5_id;
    {
        // As the welcome wizard: an XL 5T as its template makes it, a favorite in it.
        Run run{folder.paths};
        xl5_id                     = select_config_of_template(run, "xl-5t");
        favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
        favorite.hw_config_id      = xl5_id;
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    REQUIRE(fs::remove(folder.selection_file()));

    // A start without a stored selection.
    Run run{folder.paths, [&favorite] { return favorite; }};
    const std::vector<std::string> candidates =
        configs_with_printer_preset(run, favorite.printer_preset_id);
    REQUIRE(candidates.size() > 1);
    REQUIRE(first_config_by_name(run, candidates) != xl5_id);
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);
    CHECK(run.presets().selected_preset_ids().printer_id == favorite.printer_preset_id);

    // A new project without a last selection, after another XL was used.
    select_config_of_template(run, "xl-2t");
    save_project_with_own_config(run, project_file);
    open_project(run, project_file);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);
}

TEST_CASE(
    "Without the printer configuration of the favorite, a new project gets the favorite printer "
    "in the one used last, also before it is stored",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    // A favorite of a version which did not store it, and one whose configuration is gone.
    for (const std::string& favorite_config : {std::string{}, std::string{"no-such-config"}}) {
        DataFolder folder;
        const fs::path project_file = folder.root / "project.3mf";
        FavoritePrinter favorite{.hw_config_id = favorite_config};
        Run run{folder.paths, [&favorite] { return favorite; }};
        const auto first_project = run.project_interactor.selected_project_id();
        save_project_with_own_config(run, project_file);

        // XLs as their templates make them, nothing stored.
        const std::string xl5_id   = select_config_of_template(run, "xl-5t");
        favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
        const std::vector<std::string> candidates =
            configs_with_printer_preset(run, favorite.printer_preset_id);
        const std::string first = first_config_by_name(run, candidates);
        REQUIRE(first != xl5_id);

        open_project(run, project_file);
        const auto opened = run.project_interactor.selected_project_id();
        // Its own printer configuration selected again: one which no other project can select.
        run.presets().select_printer_config(run.presets().selected_preset_ids().hw_config_id);
        run.project_interactor.new_project();
        CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);

        // Another XL selected in the first project: from then on that one.
        std::string other_id;
        for (const std::string& id : candidates) {
            if (id != xl5_id) {
                other_id = id;
            }
        }
        REQUIRE(!other_id.empty());
        run.project_interactor.select_project(first_project);
        run.presets().select_printer_config(other_id);
        run.project_interactor.select_project(opened);
        run.project_interactor.new_project();
        CHECK(run.presets().selected_preset_ids().hw_config_id == other_id);
    }
}

TEST_CASE(
    "Without the printer configuration of the favorite, the one used last is the last one with "
    "the favorite printer preset, not the last printer",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    Run run{folder.paths, [&favorite] { return favorite; }};
    save_project_with_own_config(run, project_file);

    // An XL 2T, then an XL 5T: the one used later, although an XL 2T comes first by name.
    const std::string xl2_id   = select_config_of_template(run, "xl-2t");
    const std::string xl5_id   = select_config_of_template(run, "xl-5t");
    favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
    const std::vector<std::string> candidates =
        configs_with_printer_preset(run, favorite.printer_preset_id);
    REQUIRE(first_config_by_name(run, {xl2_id, xl5_id}) == xl2_id);

    // Another project on another printer (the default one, a CORE One), without the favorite
    // printer preset.
    run.project_interactor.new_project();
    REQUIRE(std::ranges::find(candidates, run.default_config_id) == candidates.end());
    run.presets().select_printer_config(run.default_config_id);
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == run.default_config_id);

    open_project(run, project_file);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);
}

TEST_CASE(
    "Without the printer configuration of the favorite, a printer used later without the "
    "favorite printer preset does not hide the one of the selection read at the start",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    std::string xl5_id;
    std::string default_config_id;
    {
        Run run{folder.paths};
        default_config_id = run.default_config_id;
        save_project_with_own_config(run, project_file);
        xl5_id                     = select_config_of_template(run, "xl-5t");
        favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    Run run{folder.paths, [&favorite] { return favorite; }};
    REQUIRE(run.report.printer_config_restored);
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl5_id);
    const std::vector<std::string> candidates =
        configs_with_printer_preset(run, favorite.printer_preset_id);
    REQUIRE(first_config_by_name(run, candidates) != xl5_id);
    REQUIRE(std::ranges::find(candidates, default_config_id) == candidates.end());
    run.presets().select_printer_config(default_config_id);

    open_project(run, project_file);
    const auto opened = run.project_interactor.selected_project_id();
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);

    // An XL used in this session comes before the one of the selection read at the start.
    const std::string xl2_id = select_config_of_template(run, "xl-2t");
    run.project_interactor.select_project(opened);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl2_id);
}

TEST_CASE(
    "Without the printer configuration of the favorite, the one used last is also that of a "
    "project or config container selected again",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    Run run{folder.paths, [&favorite] { return favorite; }};
    save_project_with_own_config(run, project_file);

    // A tab on an XL 2T and one on an XL 5T, both as their templates make them.
    const auto xl2_project     = run.project_interactor.selected_project_id();
    const std::string xl2_id   = select_config_of_template(run, "xl-2t");
    favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
    run.project_interactor.new_project();
    REQUIRE(select_config_of_template(run, "xl-5t") != xl2_id);
    const std::vector<std::string> candidates =
        configs_with_printer_preset(run, favorite.printer_preset_id);
    REQUIRE(std::ranges::find(candidates, xl2_id) != candidates.end());

    // The XL 2T tab selected again, then a project with a printer configuration of its own.
    run.project_interactor.select_project(xl2_project);
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl2_id);
    open_project(run, project_file);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl2_id);
}

TEST_CASE(
    "Without the printer configuration of the favorite, the one used last is also the printer "
    "which the welcome wizard selects",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    Run run{folder.paths, [&favorite] { return favorite; }};
    save_project_with_own_config(run, project_file);

    const std::string xl2_id   = select_config_of_template(run, "xl-2t");
    favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
    const std::string xl5_id   = run.config_id_of_template("xl-5t");
    REQUIRE(!xl5_id.empty());
    REQUIRE(xl5_id != xl2_id);

    // As the welcome wizard, after it has made the printer configuration.
    run.presets().select_printer_preset(xl5_id, favorite.printer_preset_id);
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl5_id);

    open_project(run, project_file);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);
}

TEST_CASE(
    "Without the printer configuration of the favorite, the one used last is also that of a "
    "printer which undo selects again",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    Run run{folder.paths, [&favorite] { return favorite; }, true};
    save_project_with_own_config(run, project_file);
    Slic3r::Biz::IUndoProvider& undo = run.project_interactor.undo_provider();

    // As the printer list of the sidebar: each printer selected with a snapshot.
    const std::string xl2_id = select_config_of_template(run, "xl-2t");
    undo.take_snapshot(Slic3r::Biz::UndoSnapshotType::SelectPrinterPreset);
    favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
    const std::string xl5_id   = select_config_of_template(run, "xl-5t");
    undo.take_snapshot(Slic3r::Biz::UndoSnapshotType::SelectPrinterPreset);
    REQUIRE(xl2_id != xl5_id);

    REQUIRE(undo.is_undo_possible());
    undo.select_snapshot(Slic3r::Biz::UndoSnapshotSelection::Prev{});
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl2_id);

    open_project(run, project_file);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl2_id);
}

TEST_CASE(
    "Until a printer configuration is selected, the one used last is that of the selection read "
    "at the start",
    "[PresetStatePersistence][FavoritePrinterConfig][NewProjectSelection]"
)
{
    DataFolder folder;
    const fs::path project_file = folder.root / "project.3mf";
    FavoritePrinter favorite;
    std::string xl5_id;
    {
        Run run{folder.paths};
        // The configuration of the file is changed and stored: the file has one of its own.
        save_project_with_own_config(run, project_file);
        xl5_id                     = select_config_of_template(run, "xl-5t");
        favorite.printer_preset_id = run.presets().selected_preset_ids().printer_id;
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }

    Run run{folder.paths, [&favorite] { return favorite; }};
    REQUIRE(run.report.printer_config_restored);
    REQUIRE(run.presets().selected_preset_ids().hw_config_id == xl5_id);
    REQUIRE(
        first_config_by_name(run, configs_with_printer_preset(run, favorite.printer_preset_id))
        != xl5_id
    );
    open_project(run, project_file);
    run.project_interactor.new_project();
    CHECK(run.presets().selected_preset_ids().hw_config_id == xl5_id);
}

TEST_CASE(
    "Without the printer configuration of the favorite and one used last, the favorite printer "
    "is in the first printer configuration by name",
    "[PresetStatePersistence][FavoritePrinterConfig]"
)
{
    DataFolder folder;
    std::string printer_id;
    std::string xl5_id;
    {
        Run run{folder.paths};
        xl5_id     = select_config_of_template(run, "xl-5t");
        printer_id = run.presets().selected_preset_ids().printer_id;
        REQUIRE(run.presets().save_user_preset_state() == PresetStateSaveResult::Saved);
    }
    REQUIRE(fs::remove(folder.selection_file()));

    for (const std::string& favorite_config : {std::string{}, std::string{"no-such-config"}}) {
        Run run{folder.paths, [&] { return FavoritePrinter{printer_id, favorite_config}; }};
        const std::string first =
            first_config_by_name(run, configs_with_printer_preset(run, printer_id));
        REQUIRE(first != xl5_id);
        CHECK(run.presets().selected_preset_ids().hw_config_id == first);
    }
}

TEST_CASE(
    "A printer favorite of an older version unstarred in one configuration stays in the others",
    "[PresetStatePersistence][FavoritePrinterConfig]"
)
{
    DataFolder folder;
    Run run{folder.paths};
    const std::string indx_4t = run.config_id_of_template("c1indx-4t");
    REQUIRE(!indx_4t.empty());
    // The printer preset of the CORE One INDX, with the 8T selected.
    const std::string indx_8t = select_config_of_template(run, "c1indx-8t");
    const std::string indx    = run.presets().selected_preset_ids().printer_id;
    // The list of the printer presets of the selection has the selected configuration only.
    for (size_t i = 0; i < run.presets().printer_presets().items().size(); ++i) {
        REQUIRE(run.presets().printer_presets().items().at(i).hw_printer_config_id == indx_8t);
    }

    // All printer configurations which have the printer preset, whichever is selected.
    const std::vector<std::string> config_ids = run.presets().printer_preset_config_ids(indx);
    CHECK(std::ranges::find(config_ids, indx_4t) != config_ids.end());
    CHECK(std::ranges::find(config_ids, indx_8t) != config_ids.end());
    for (const std::string& id : configs_with_printer_preset(run, indx)) {
        CHECK(std::ranges::find(config_ids, id) != config_ids.end());
    }

    // A favorite stored without its printer configurations, unstarred in the selected 8T and
    // then in 4T, as the star of the printer list does it (toggle_printer_favorite_star()).
    Slic3r::App::AppSettingsAdvanced settings;
    settings.printer_favorite_presets = {indx};
    settings.toggle_printer_favorite_preset(indx, indx_8t, config_ids);
    CHECK_FALSE(settings.contains_printer_favorite_preset(indx, indx_8t));
    CHECK(settings.contains_printer_favorite_preset(indx, indx_4t));
    settings.toggle_printer_favorite_preset(
        indx,
        indx_4t,
        run.presets().printer_preset_config_ids(indx)
    );
    CHECK_FALSE(settings.contains_printer_favorite_preset(indx, indx_4t));
    CHECK(settings.printer_favorite_presets.empty());
}

TEST_CASE(
    "The star of a printer of the printer list is a favorite in its printer configuration only",
    "[PresetStatePersistence][FavoritePrinterConfig][PrinterFavoriteStar]"
)
{
    using Slic3r::App::printer_favorite_star;
    using Slic3r::App::toggle_printer_favorite_star;
    using Slic3r::Domain::Preset::HwPrinterConfig;

    DataFolder folder;
    Run run{folder.paths};
    // The 4T selected: the list of the printer presets of the selection has the 4T only.
    const std::string indx_4t_id = select_config_of_template(run, "c1indx-4t");
    const std::string indx_8t_id = run.config_id_of_template("c1indx-8t");
    REQUIRE(!indx_4t_id.empty());
    REQUIRE(!indx_8t_id.empty());
    const HwPrinterConfig& indx_4t = run.printer_configs().at(indx_4t_id);
    const HwPrinterConfig& indx_8t = run.printer_configs().at(indx_8t_id);

    // Both printers have the printer preset of the CORE One INDX, which the first start wizard
    // stars, each in its own printer configuration, whichever printer is selected.
    const std::optional<FavoritePrinter> favorite_4t = run.presets().printer_favorite_of(indx_4t);
    const std::optional<FavoritePrinter> favorite_8t = run.presets().printer_favorite_of(indx_8t);
    REQUIRE(favorite_4t.has_value());
    REQUIRE(favorite_8t.has_value());
    CHECK(favorite_4t->hw_config_id == indx_4t_id);
    CHECK(favorite_8t->hw_config_id == indx_8t_id);
    CHECK(favorite_4t->printer_preset_id == favorite_8t->printer_preset_id);
    const std::string indx = favorite_8t->printer_preset_id;

    // A printer whose configuration the bundle does not have stands for the configuration which
    // selecting it selects; one which matches none has no star.
    HwPrinterConfig stored_8t = indx_8t;
    stored_8t.id              = "configuration-of-a-stored-printer";
    const std::optional<std::string> selected_by_8t =
        run.presets().find_external_printer_config(stored_8t);
    REQUIRE(selected_by_8t.has_value());
    const std::optional<FavoritePrinter> favorite_stored =
        run.presets().printer_favorite_of(stored_8t);
    REQUIRE(favorite_stored.has_value());
    CHECK(favorite_stored->hw_config_id == *selected_by_8t);
    HwPrinterConfig unknown = stored_8t;
    unknown.tool_count      = 99;
    CHECK_FALSE(run.presets().printer_favorite_of(unknown).has_value());

    Slic3r::App::AppSettingsAdvanced settings;
    CHECK(printer_favorite_star(settings, run.presets(), unknown) == std::nullopt);
    CHECK(toggle_printer_favorite_star(settings, run.presets(), unknown) == std::nullopt);
    CHECK(settings.printer_favorite_presets.empty());
    CHECK(printer_favorite_star(settings, run.presets(), indx_4t) == false);
    CHECK(printer_favorite_star(settings, run.presets(), indx_8t) == false);

    // Starring the 8T leaves the 4T unstarred.
    CHECK(toggle_printer_favorite_star(settings, run.presets(), indx_8t) == true);
    CHECK(printer_favorite_star(settings, run.presets(), indx_8t) == true);
    CHECK(printer_favorite_star(settings, run.presets(), indx_4t) == false);
    CHECK(settings.contains_printer_favorite_preset(indx, indx_8t_id));
    CHECK_FALSE(settings.contains_printer_favorite_preset(indx, indx_4t_id));

    // The star is stored with the settings of the application.
    Slic3r::App::AppSettingsAdvanced loaded;
    REQUIRE(Slic3r::App::load_app_settings_advanced(ordered_json(settings), loaded).empty());
    CHECK(printer_favorite_star(loaded, run.presets(), indx_8t) == true);
    CHECK(printer_favorite_star(loaded, run.presets(), indx_4t) == false);

    // Unstarring it again leaves no favorite.
    CHECK(toggle_printer_favorite_star(loaded, run.presets(), indx_8t) == false);
    CHECK(printer_favorite_star(loaded, run.presets(), indx_8t) == false);
    CHECK(printer_favorite_star(loaded, run.presets(), indx_4t) == false);
    CHECK(loaded.printer_favorite_presets.empty());
    Slic3r::App::AppSettingsAdvanced reloaded;
    REQUIRE(Slic3r::App::load_app_settings_advanced(ordered_json(loaded), reloaded).empty());
    CHECK(printer_favorite_star(reloaded, run.presets(), indx_8t) == false);

    // A favorite of an older version is starred in both; unstarring the 4T keeps the 8T.
    reloaded.printer_favorite_presets = {indx};
    CHECK(printer_favorite_star(reloaded, run.presets(), indx_4t) == true);
    CHECK(printer_favorite_star(reloaded, run.presets(), indx_8t) == true);
    CHECK(toggle_printer_favorite_star(reloaded, run.presets(), indx_4t) == false);
    CHECK(printer_favorite_star(reloaded, run.presets(), indx_8t) == true);
}
