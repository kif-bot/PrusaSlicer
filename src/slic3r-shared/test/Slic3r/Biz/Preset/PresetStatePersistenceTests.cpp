#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <ranges>
#include <set>
#include <string>

#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Config/HwConfigJson.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"

namespace {

namespace fs = boost::filesystem;
using nlohmann::ordered_json;
using Slic3r::Biz::Preset::PresetInteractor;
using Slic3r::Biz::Preset::PresetItem;
using Slic3r::Biz::Preset::PresetItemObservableList;
using Slic3r::Biz::Preset::PresetStateRestoreReport;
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
struct Run
{
    Slic3r::Domain::Workbench workbench;
    Slic3r::App::Platform::StdMainThreadDispatcher main_thread_dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{
        main_thread_dispatcher
    };
    Tests::JobManagerScope job_manager_scope{main_thread_dispatcher};
    Slic3r::Test::MockThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Biz::ProjectInteractor
        project_interactor{workbench, main_thread_dispatcher, thumbnail_image_generator};
    /** @brief The printer configuration of a new project, before the selection is restored. */
    std::string default_config_id;
    PresetStateRestoreReport report;

    explicit Run(const IO::BundlePaths& paths)
    {
        presets().set_use_hw_config_short_name(false);
        presets().load_preset_bundle(paths);
        project_interactor.new_project();
        default_config_id = presets().selected_preset_ids().hw_config_id;
        report            = presets().restore_preset_selection();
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
        REQUIRE(run.presets().save_user_preset_state());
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
        REQUIRE(run.presets().save_user_preset_state());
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
    "A damaged selection file is kept as a copy and does not stop the start",
    "[PresetStatePersistence]"
)
{
    DataFolder folder;
    {
        Run run{folder.paths};
        REQUIRE(run.presets().save_user_preset_state());
    }
    const std::string damaged = "{\"version\": 1, \"printer_config\": ";
    write_text(folder.selection_file(), damaged);

    SelectedPresetIds selected;
    {
        Run run{folder.paths};
        CHECK(!run.report.selection_error.empty());
        CHECK(!run.report.printer_config_restored);
        CHECK(is_default_printer(run));

        // The next selection is stored again, and what could not be read is kept.
        selected = select_non_default_presets(run);
        REQUIRE(run.presets().save_user_preset_state());
    }
    const std::vector<fs::path> copies = files_starting_with(
        folder.selection_file().parent_path(),
        std::string{IO::PRESET_SELECTION_FILE_NAME} + ".damaged-"
    );
    REQUIRE(copies.size() == 1);
    CHECK(read_text(copies[0]) == damaged);

    Run restarted{folder.paths};
    CHECK(restarted.report.empty());
    CHECK(restarted.presets().selected_preset_ids().hw_config_id == selected.hw_config_id);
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
        REQUIRE(run.presets().save_user_preset_state());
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
        REQUIRE(run.presets().save_user_preset_state());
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

        REQUIRE(run.presets().save_user_preset_state());
        ordered_json saved = read_json(folder.printer_configs_file());
        CHECK(config_entry(saved, xl_id).value("template_id", "") == "xl-1t");
    }

    // The entries which were not used are written back as they were.
    const ordered_json saved = read_json(folder.printer_configs_file());
    CHECK(std::ranges::count(saved.at("printer_configs"), unknown_vendor) == 1);
    CHECK(std::ranges::count(saved.at("printer_configs"), unreadable) == 1);
}

TEST_CASE(
    "A stored printer configuration without printer presets gives way to its template",
    "[PresetStatePersistence]"
)
{
    // The XL templates of this bundle have no printer presets.
    DataFolder folder{Tests::get_datadir()};
    std::string xl_id;
    {
        Run run{folder.paths};
        xl_id = run.config_id_of_template("xl-2t");
        REQUIRE(!xl_id.empty());
        REQUIRE(run.presets().save_user_preset_state());
    }
    const size_t stored_count =
        read_json(folder.printer_configs_file()).at("printer_configs").size();

    Run restarted{folder.paths};
    CHECK(!restarted.printer_configs().contains(xl_id));
    CHECK(
        std::ranges::any_of(
            restarted.report.not_loaded_printer_configs,
            [](const auto& entry) { return entry.name.find("XL 2T") != std::string::npos; }
        )
    );
    // As without the stored one: the template has a configuration.
    const std::string new_xl_id = restarted.config_id_of_template("xl-2t");
    CHECK(!new_xl_id.empty());
    CHECK(new_xl_id != xl_id);

    // The stored one stays, and no second one of the same template is stored.
    REQUIRE(restarted.presets().save_user_preset_state());
    ordered_json saved = read_json(folder.printer_configs_file());
    CHECK(saved.at("printer_configs").size() == stored_count);
    CHECK(config_entry(saved, xl_id).value("template_id", "") == "xl-2t");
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
        REQUIRE(run.presets().save_user_preset_state());
    }

    Run idle{folder.paths};

    // Meanwhile another instance changes the fifth nozzle of the XL 5T and the selection.
    ordered_json json                                    = read_json(folder.printer_configs_file());
    config_entry(json, xl5_id).at("tools").at("4")["id"] = "0.6";
    const std::string other_configs                      = json.dump(4);
    write_text(folder.printer_configs_file(), other_configs);
    const std::string other_selection = "{\"version\": 1, \"from\": \"another instance\"}";
    write_text(folder.selection_file(), other_selection);

    REQUIRE(idle.presets().save_user_preset_state());
    CHECK(read_text(folder.printer_configs_file()) == other_configs);
    CHECK(read_text(folder.selection_file()) == other_selection);

    // A change of another printer is written next to the change of the other instance.
    idle.presets().select_printer_config(xl2_id);
    REQUIRE(idle.presets().select_printer_tool_item(1, "0.6"));
    REQUIRE(idle.presets().save_user_preset_state());
    json = read_json(folder.printer_configs_file());
    CHECK(config_entry(json, xl5_id).at("tools").at("4").at("id") == "0.6");
    CHECK(config_entry(json, xl2_id).at("tools").at("1").at("id") == "0.6");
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
    CHECK(run.presets().save_user_preset_state());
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
    CHECK(!run.presets().save_user_preset_state());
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
