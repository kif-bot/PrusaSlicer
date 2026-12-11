#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_approx.hpp>

#include "Slic3r/App/LegacyImport/LegacyImportFlow.hpp"
#include "Slic3r/App/LegacyImport/LegacyImportReportModel.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"
#include "Slic3r/TestUtils/HwConfigUtils.hpp"

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>

#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <sstream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// The steps of the desktop import of presets of PrusaSlicer 2.9 that do not need the UI: whether
// an import is busy (the menu items), and the commit with the reload after it.

namespace {

namespace fs = boost::filesystem;
namespace IO = Slic3r::Biz::Preset::IO;
using Slic3r::App::LegacyImport::commit_and_reload;
using Slic3r::App::LegacyImport::count_not_loaded;
using Slic3r::App::LegacyImport::LegacyConfigSourceType;
using Slic3r::App::LegacyImport::LegacyImportCommitOutcome;
using Slic3r::App::LegacyImport::LegacyImportReportModel;
using Slic3r::App::LegacyImport::LegacyImportSession;
using Slic3r::App::LegacyImport::load_legacy_config;
using Slic3r::Biz::Preset::LegacyPresetImportPlan;
using Slic3r::Biz::Preset::LegacyPresetImportSourceType;
using Slic3r::Biz::Preset::LegacyPresetKind;
using Slic3r::Biz::Preset::LegacyPresetSource;
using State = LegacyImportSession::State;

fs::path fixture(const std::string& name)
{
    return fs::path{TEST_DATA_DIR} / name;
}

/**
 * @brief The presets of the application, and empty folders of the user (presets, printer
 * configurations, physical printers).
 */
struct Presets
{
    const fs::path temp{fs::temp_directory_path() / fs::unique_path()};
    const IO::BundlePaths paths{
        [this]
        {
            IO::BundlePaths result{
                IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})
            };
            result.user_config_path     = (temp / "config").string();
            result.user_printer_configs = true;
            return result;
        }()
    };
    const fs::path physical_printer_dir{temp / "physical_printer"};
    const Slic3r::Domain::Preset::Bundle bundle{IO::load_bundle(paths)};

    ~Presets()
    {
        boost::system::error_code error;
        fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), error);
        fs::remove_all(temp, error);
    }
};

std::size_t count_files(const fs::path& dir)
{
    boost::system::error_code error;
    if (!fs::is_directory(dir, error)) {
        return 0;
    }
    std::size_t count = 0;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator(dir)) {
        count += fs::is_regular_file(entry.path()) ? 1 : 0;
    }
    return count;
}

/// The uuids of the physical printers `storage` loaded.
std::set<std::string> uuids(const Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage& storage)
{
    std::set<std::string> result;
    for (const auto& [uuid, printer] : storage.all_printers()) {
        result.insert(uuid);
    }
    return result;
}

void overwrite(const fs::path& file, const std::string& text)
{
    boost::nowide::ofstream out(file.string(), std::ios::binary | std::ios::trunc);
    out << text;
}

/// All the text the report dialog shows, copies or saves.
std::string visible_text(const LegacyImportReportModel& model)
{
    std::string text =
        model.summary() + "\n" + model.password_hint() + "\n" + model.report_text() + "\n";
    if (model.mode() == LegacyImportReportModel::Mode::Result) {
        text += model.result_notification_text() + "\n";
    }
    for (const LegacyImportReportModel::Row& row : model.rows()) {
        text += row.kind + "|" + row.title + "|" + row.outcome + "|" + row.reason + "\n";
        for (const std::string& detail : row.details) {
            text += detail + "\n";
        }
    }
    return text;
}

} // namespace

TEST_CASE("An import of legacy presets is busy until its report closes", "[legacy_import_dialog]")
{
    LegacyImportSession session;
    CHECK(session.state() == State::Idle);
    CHECK_FALSE(session.busy());

    const std::optional<std::size_t> first = session.start();
    REQUIRE(first);
    CHECK(session.state() == State::Planning);
    CHECK(session.busy());
    // The menu items are disabled; a second import does not start (and does not replace the job).
    CHECK_FALSE(session.start());
    CHECK(session.is_current(*first));

    session.planned(*first, true);
    CHECK(session.state() == State::Reviewing);
    CHECK(session.busy());
    CHECK_FALSE(session.start());

    session.finished(*first);
    CHECK(session.state() == State::Idle);
    CHECK_FALSE(session.busy());
    // A late callback of the finished import does nothing.
    CHECK_FALSE(session.is_current(*first));

    SECTION("an error ends it")
    {
        const std::optional<std::size_t> second = session.start();
        REQUIRE(second);
        session.finished(*second);
        CHECK_FALSE(session.busy());
        CHECK(session.start());
    }
    SECTION("a report waiting for another dialog does not block a new import, which drops it")
    {
        const std::optional<std::size_t> waiting = session.start();
        REQUIRE(waiting);
        session.planned(*waiting, false);
        CHECK(session.state() == State::Pending);
        CHECK_FALSE(session.busy());

        const std::optional<std::size_t> newer = session.start();
        REQUIRE(newer);
        CHECK_FALSE(session.is_current(*waiting));
        // "Show report" of the dropped plan does nothing.
        CHECK_FALSE(session.reviewing(*waiting));
        CHECK(session.state() == State::Planning);
    }
    SECTION("a waiting report opens later")
    {
        const std::optional<std::size_t> waiting = session.start();
        REQUIRE(waiting);
        session.planned(*waiting, false);
        CHECK(session.reviewing(*waiting));
        CHECK(session.state() == State::Reviewing);
        CHECK(session.busy());
    }
}

TEST_CASE("A confirmed legacy import stays busy until it is written", "[legacy_import_dialog]")
{
    LegacyImportSession session;
    const std::optional<std::size_t> generation = session.start();
    REQUIRE(generation);
    session.planned(*generation, true);

    session.confirmed(*generation);
    CHECK(session.state() == State::Committing);
    CHECK(session.busy());
    // A second import command before the queued write neither starts nor drops it.
    CHECK_FALSE(session.start());
    CHECK(session.is_current(*generation));
    CHECK(session.state() == State::Committing);

    SECTION("the write ends it")
    {
        session.finished(*generation);
        CHECK_FALSE(session.busy());
        CHECK_FALSE(session.is_current(*generation));
        CHECK(session.start());
    }
    SECTION("at shutdown, the queued write does nothing")
    {
        session.shut_down();
        CHECK_FALSE(session.is_current(*generation));
    }
}

TEST_CASE("A legacy import still planned at shutdown does nothing", "[legacy_import_dialog]")
{
    LegacyImportSession session;
    const std::optional<std::size_t> generation = session.start();
    REQUIRE(generation);

    session.shut_down();
    CHECK_FALSE(session.busy());
    // The result of the plan job, already queued or still to come, is dropped.
    CHECK_FALSE(session.is_current(*generation));
    session.planned(*generation, true);
    CHECK(session.state() == State::Idle);
    CHECK_FALSE(session.start());
}

TEST_CASE("A legacy import is written and loaded again in one step", "[legacy_import_dialog]")
{
    const Presets presets;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        LegacyPresetImportSourceType::DataDir,
        fixture("legacy_2_9_7_datadir"),
        presets.bundle
    )};
    REQUIRE_FALSE(plan.presets.empty());
    REQUIRE_FALSE(plan.physical_printers.empty());

    std::vector<std::string> steps;
    std::size_t preset_files_at_reload      = 0;
    std::size_t printer_files_at_reload     = 0;
    const LegacyImportCommitOutcome outcome = commit_and_reload(
        plan,
        presets.paths,
        [&]
        {
            steps.push_back("presets");
            // Everything is written before the reload starts.
            preset_files_at_reload = count_files(fs::path{presets.paths.user_bundle_path});
            // What the application does then: the written presets load.
            (void) IO::load_bundle(presets.paths);
        },
        [&]
        {
            steps.push_back("physical printers");
            printer_files_at_reload = count_files(presets.physical_printer_dir);
        },
        presets.physical_printer_dir
    );

    // The commit and both reloads ran within the call, in this order: on the main thread no
    // save of the application can run between them.
    CHECK(steps == std::vector<std::string>{"presets", "physical printers"});
    REQUIRE(outcome.result);
    CHECK(outcome.commit_error.empty());
    CHECK(outcome.reload_error.empty());
    CHECK_FALSE(outcome.result->files.empty());
    CHECK(preset_files_at_reload >= outcome.result->files.size());
    CHECK(printer_files_at_reload == outcome.result->physical_printer_files.size());
    CHECK(printer_files_at_reload >= 1);
}

TEST_CASE("A legacy import counts what it wrote and is not loaded", "[legacy_import_dialog]")
{
    const Presets presets;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        LegacyPresetImportSourceType::DataDir,
        fixture("legacy_2_9_7_datadir"),
        presets.bundle
    )};
    REQUIRE_FALSE(plan.presets.empty());
    REQUIRE_FALSE(plan.printer_configs.empty());
    REQUIRE_FALSE(plan.physical_printers.empty());

    // A file the loader cannot read: it logs it and goes on, the reload does not fail.
    const bool corrupt = GENERATE(false, true);
    INFO("corrupt: " << corrupt);

    std::optional<Slic3r::Domain::Preset::Bundle> loaded;
    std::optional<Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage> printers;
    const LegacyImportCommitOutcome outcome = commit_and_reload(
        plan,
        presets.paths,
        [&]
        {
            if (corrupt) {
                for (const LegacyPresetImportPlan::Preset& planned : plan.presets) {
                    const fs::path path{IO::preset_path(
                        presets.paths,
                        planned.preset.kind,
                        planned.name,
                        planned.vendor_id,
                        planned.repo_id
                    )};
                    if (fs::exists(path)) {
                        // Valid YAML, but not a preset.
                        overwrite(path, "- not a preset\n");
                        break;
                    }
                }
            }
            const fs::path printer_configs{
                fs::path{presets.paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME
            };
            if (corrupt) {
                // Empty: the printer configurations cannot be read.
                overwrite(printer_configs, "");
            }
            loaded = IO::load_bundle(presets.paths);
            // As PresetInteractor::load_preset_bundle() adds the configurations of the user; one
            // it cannot read is logged.
            if (const auto configs = IO::load_user_printer_configs(printer_configs)) {
                for (const auto& config : configs->configs) {
                    loaded->printer_configs.emplace(config.id, config);
                }
            }
        },
        [&]
        {
            if (corrupt) {
                for (const fs::directory_entry& entry :
                     fs::directory_iterator(presets.physical_printer_dir))
                {
                    if (fs::is_regular_file(entry.path())) {
                        overwrite(entry.path(), "{ \"uuid\": ");
                        break;
                    }
                }
            }
            printers.emplace(presets.physical_printer_dir);
        },
        presets.physical_printer_dir,
        [&](const Slic3r::Biz::Preset::LegacyPresetImportResult& result)
        { return count_not_loaded(plan, result, presets.paths, *loaded, uuids(*printers)); }
    );

    REQUIRE(outcome.result);
    CHECK(outcome.commit_error.empty());
    CHECK(outcome.reload_error.empty());
    REQUIRE_FALSE(outcome.result->files.empty());
    REQUIRE_FALSE(outcome.result->physical_printer_files.empty());
    REQUIRE_FALSE(outcome.result->printer_configs_file.empty());
    // One preset, the printer configurations and one physical printer are written but not loaded.
    CHECK(outcome.not_loaded == (corrupt ? 2 + plan.printer_configs.size() : 0));
}

TEST_CASE(
    "A legacy import whose presets cannot be loaded again keeps its result",
    "[legacy_import_dialog]"
)
{
    const Presets presets;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        LegacyPresetImportSourceType::DataDir,
        fixture("legacy_2_9_7_datadir"),
        presets.bundle
    )};

    bool printers_reloaded                  = false;
    const LegacyImportCommitOutcome outcome = commit_and_reload(
        plan,
        presets.paths,
        [] { throw std::runtime_error("The preset folder is gone."); },
        [&] { printers_reloaded = true; },
        presets.physical_printer_dir
    );

    // Written: the result is there for the report, and the error of the reload too.
    REQUIRE(outcome.result);
    CHECK(outcome.commit_error.empty());
    CHECK(outcome.reload_error == "The preset folder is gone.");
    for (const std::string& file : outcome.result->files) {
        CHECK(fs::is_regular_file(fs::path{file}));
    }
    // The physical printers are loaded again although the presets failed.
    CHECK(printers_reloaded);
    const LegacyImportReportModel report{
        LegacyImportReportModel::from_result(*outcome.result, plan.printer_configs.size())
    };
    CHECK(report.counts().presets >= 1);
}

TEST_CASE("Credentials of a legacy import never reach its report", "[legacy_import_dialog]")
{
    const Presets presets;
    const std::vector<std::string> markers{"Sx-pw-7781", "Sx-key-3302", "Sx-url-5519"};
    const std::vector<LegacyPresetSource> sources{
        LegacyPresetSource{
            .kind   = LegacyPresetKind::PhysicalPrinter,
            .name   = "MK4S Password",
            .origin = "physical_printer/MK4S Password.ini",
            .ini =
                "host_type = prusalink\n"
                "preset_name = Original Prusa MK4S 0.4 nozzle\n"
                "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
                "print_host = 192.168.0.30\n"
                "printer_technology = FFF\n"
                "printhost_authorization_type = user\n"
                "printhost_password = Sx-pw-7781\n"
                "printhost_user = maker\n",
        },
        LegacyPresetSource{
            .kind   = LegacyPresetKind::PhysicalPrinter,
            .name   = "MK4S Key",
            .origin = "physical_printer/MK4S Key.ini",
            .ini =
                "host_type = octoprint\n"
                "preset_name = Original Prusa MK4S 0.4 nozzle\n"
                "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
                "print_host = http://maker:Sx-url-5519@192.168.0.31/\n"
                "printer_technology = FFF\n"
                "printhost_apikey = Sx-key-3302\n"
                "printhost_authorization_type = key\n",
        },
    };
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        sources,
        presets.bundle,
        Slic3r::Biz::Preset::read_legacy_system_presets(fixture("legacy_2_9_7_datadir"))
    )};
    const LegacyImportReportModel planned{LegacyImportReportModel::from_plan(plan)};
    REQUIRE(planned.rows().size() == 2);
    const std::string planned_text = visible_text(planned);
    INFO(planned_text);
    for (const std::string& marker : markers) {
        CHECK(planned_text.find(marker) == std::string::npos);
    }

    const LegacyImportCommitOutcome outcome =
        commit_and_reload(plan, presets.paths, {}, {}, presets.physical_printer_dir);
    REQUIRE(outcome.result);
    const LegacyImportReportModel imported{
        LegacyImportReportModel::from_result(*outcome.result, plan.printer_configs.size())
    };
    const std::string imported_text = visible_text(imported);
    INFO(imported_text);
    for (const std::string& marker : markers) {
        CHECK(imported_text.find(marker) == std::string::npos);
    }
    // The printers were written, so the result reports on real imports.
    CHECK(imported.counts().physical_printers + imported.counts().skipped == 2);
}

namespace {

/// A file of the test, removed at the end.
struct TempFile
{
    const fs::path path;

    TempFile(const std::string& extension, const std::string& content) :
        path{fs::temp_directory_path() / fs::unique_path("legacy-config-%%%%-%%%%" + extension)}
    {
        boost::nowide::ofstream file(path.string(), std::ios::binary);
        file << content;
    }

    ~TempFile()
    {
        boost::system::error_code error;
        fs::remove(path, error);
    }
};

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return std::string{std::istreambuf_iterator<char>{file}, {}};
}

/// A 3MF project of PrusaSlicer 2.x whose configuration (Metadata/Slic3r_PE.config) has the keys of
/// `ini`, as G-code comments after the generator line, or a project with the given files.
void write_3mf(const fs::path& path, const std::vector<std::pair<std::string, std::string>>& files)
{
    using Slic3r::Biz::Algorithms::ZipArchive;
    ZipArchive archive{ZipArchive::open(path.string(), ZipArchive::Mode::Write)};
    REQUIRE(archive.is_open());
    for (const auto& [name, content] : files) {
        REQUIRE(archive.add_entry(name, content.data(), content.size()));
    }
    REQUIRE(archive.close());
}

std::string project_config(const std::string& ini)
{
    std::string config = "; generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n";
    std::istringstream lines{ini};
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.front() != '#') {
            config += "; " + line + "\n";
        }
    }
    return config;
}

const std::string MODEL =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<model unit=\"millimeter\"/>\n";

} // namespace

TEST_CASE("Import Config makes the configuration of a new project", "[legacy_import_dialog]")
{
    const Presets presets;
    const std::string fixture_name = GENERATE(
        std::string{"legacy_2_9_7_mk4s_e2e.ini"},
        std::string{"legacy_2_9_7_mk4s.gcode"},
        std::string{"legacy_2_9_7_mk4s.bgcode"}
    );
    CAPTURE(fixture_name);
    const auto loaded = load_legacy_config(
        LegacyConfigSourceType::ConfigFile,
        fixture(fixture_name),
        presets.bundle
    );
    REQUIRE(loaded.has_value());
    // On the MK4S of the bundle, with the values of the file.
    const auto& metadata = loaded->preset_and_config.preset_metadata();
    CHECK(metadata.hw_config.legacy_printer_model == std::optional<std::string>{"MK4S"});
    const auto& fdm =
        std::get<Slic3r::Domain::ConfigPackFDM>(loaded->preset_and_config.config_pack());
    CHECK(fdm.print.items.opt("layer_height").get<double>() == Catch::Approx(0.15));
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 4);
    // The values imported differently, for the report.
    std::set<std::string> reported;
    for (const Slic3r::Biz::LegacyImportIssue& issue : loaded->report.issues) {
        reported.insert(issue.key);
    }
    CHECK(
        reported
        == std::set<std::string>{
            "avoid_crossing_perimeters_max_detour",
            "filament_load_time",
            "filament_unload_time"
        }
    );
}

TEST_CASE(
    "Import Config from Project takes the configuration of a project",
    "[legacy_import_dialog]"
)
{
    const Presets presets;
    const std::string ini = read_file(fixture("legacy_2_9_7_mk4s_e2e.ini"));
    const TempFile project{".3mf", ""};
    write_3mf(
        project.path,
        {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", project_config(ini)}}
    );
    const auto loaded =
        load_legacy_config(LegacyConfigSourceType::Project, project.path, presets.bundle);
    REQUIRE(loaded.has_value());
    const auto from_ini = load_legacy_config(
        LegacyConfigSourceType::ConfigFile,
        fixture("legacy_2_9_7_mk4s_e2e.ini"),
        presets.bundle
    );
    REQUIRE(from_ini.has_value());
    CHECK(loaded->preset_and_config.config_pack() == from_ini->preset_and_config.config_pack());
    // The lines of a project are read from the last one, as by PrusaSlicer 2.x: the same issues,
    // in another order.
    CHECK(loaded->report.issues.size() == from_ini->report.issues.size());
    CHECK(std::ranges::is_permutation(loaded->report.issues, from_ini->report.issues));
}

TEST_CASE(
    "Import Config refuses what is not a configuration of PrusaSlicer 2.x",
    "[legacy_import_dialog]"
)
{
    const Presets presets;
    const std::string ini = read_file(fixture("legacy_2_9_7_mk4s_e2e.ini"));
    const auto error      = [&](LegacyConfigSourceType type, const fs::path& path)
    {
        const auto loaded = load_legacy_config(type, path, presets.bundle);
        REQUIRE_FALSE(loaded.has_value());
        INFO(loaded.error());
        return loaded.error();
    };
    const auto contains = [](const std::string& text, const std::string& part)
    {
        INFO(text);
        return text.find(part) != std::string::npos;
    };

    SECTION("a JSON configuration of PrusaSlicer 3.0")
    {
        const TempFile json{".json", "{\"printer\": {}}"};
        CHECK(contains(error(LegacyConfigSourceType::ConfigFile, json.path), "PrusaSlicer 3.0"));
    }
    SECTION("a file that cannot be read")
    {
        const fs::path missing =
            fs::temp_directory_path() / fs::unique_path("missing-%%%%-%%%%.ini");
        CHECK(contains(error(LegacyConfigSourceType::ConfigFile, missing), "cannot be read"));
    }
    SECTION("no printer technology")
    {
        const TempFile print{".ini", "layer_height = 0.1\n"};
        CHECK(contains(error(LegacyConfigSourceType::ConfigFile, print.path), "cannot be read"));
    }
    SECTION("an unknown printer model")
    {
        std::string unknown_ini      = ini;
        const std::string model_line = "\nprinter_model = MK4S\n";
        REQUIRE(unknown_ini.find(model_line) != std::string::npos);
        unknown_ini.replace(
            unknown_ini.find(model_line),
            model_line.size(),
            "\nprinter_model = NO_SUCH_PRINTER\n"
        );
        const TempFile unknown{".ini", unknown_ini};
        const std::string message = error(LegacyConfigSourceType::ConfigFile, unknown.path);
        // It names the printer model (#658).
        CHECK(contains(
            message,
            "The configuration of PrusaSlicer 2.x is for the printer model \"NO_SUCH_PRINTER\", for "
            "which PrusaSlicer 3.0 has no printer profile."
        ));
        // A configuration file has no geometry to load instead.
        CHECK_FALSE(contains(message, "File > Import"));

        // The geometry of a project can be imported instead.
        const TempFile project{".3mf", ""};
        write_3mf(
            project.path,
            {{"3D/3dmodel.model", MODEL},
             {"Metadata/Slic3r_PE.config", project_config(unknown_ini)}}
        );
        CHECK(contains(
            error(LegacyConfigSourceType::Project, project.path),
            "for which PrusaSlicer 3.0 has no printer profile. To slice its objects with a printer of "
            "PrusaSlicer 3.0, load only its geometry: with File > Import > Import STL/3MF"
        ));
    }
    SECTION("a project of PrusaSlicer 3.0")
    {
        const TempFile project{".3mf", ""};
        write_3mf(
            project.path,
            {{"3D/3dmodel.model", MODEL}, {"Metadata/PrusaSlicer3_project.json", "{}"}}
        );
        CHECK(contains(error(LegacyConfigSourceType::Project, project.path), "PrusaSlicer 3.0"));
    }
    SECTION("a project without a configuration")
    {
        const TempFile project{".3mf", ""};
        write_3mf(project.path, {{"3D/3dmodel.model", MODEL}});
        CHECK(contains(error(LegacyConfigSourceType::Project, project.path), "no configuration"));
    }
    SECTION("a project whose configuration was written by PrusaSlicer 3.0")
    {
        // No project file of PrusaSlicer 3.0, but its generator line in the 2.x configuration.
        std::string config          = project_config(ini);
        const std::string generator = "; generated by PrusaSlicer 2.9.7 ";
        REQUIRE(config.starts_with(generator));
        config.replace(0, generator.size(), "; generated by PrusaSlicer 3.0.0-alpha1 ");
        const TempFile project{".3mf", ""};
        write_3mf(
            project.path,
            {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", config}}
        );
        const std::string message = error(LegacyConfigSourceType::Project, project.path);
        CHECK(contains(message, "written by PrusaSlicer 3.0"));
        CHECK(contains(message, "File > Open"));
    }
}

TEST_CASE("Import Config refuses G-code of PrusaSlicer 3.0", "[legacy_import_dialog]")
{
    // PrusaSlicer 3.0 writes its configuration in the 2.x format into the G-code (as the fixture
    // of the Biz test "Configuration block of PrusaSlicer 3.0 G-code is not migrated from 2.x").
    // The CLI takes its values as they are; Import Config imports only what PrusaSlicer 2.x wrote.
    const Presets presets;
    Slic3r::Domain::ConfigPack config{Slic3r::Biz::load_config_from_legacy_file(
        (fs::path{TEST_DATA_DIR} / "legacy_2_9_7_mk4s_e2e.ini").string()
    )};
    const std::string block{Slic3r::Biz::serialize_as_legacy_config(
        config,
        Slic3r::Test::create_dummy_hw_config(1, 0.4)
    )};

    // Told apart by the version, or, when the generator line is not the first line (a
    // post-processing script added a line before it), by the keys PrusaSlicer 2.x did not have (a
    // generator line of 2.x decides for 2.x, Fork-Issue #774).
    std::string gcode{GENERATE(std::string{}, std::string{"; post-processed\n"})};
    gcode += "; generated by PrusaSlicer 3.0.0-alpha1 on 2026-12-01 at 10:00:00 UTC\n";
    CAPTURE(gcode);
    gcode += "G28\n\n; prusaslicer_config = begin\n";
    std::istringstream lines{block};
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty()) {
            gcode += (line.starts_with(";") ? "" : "; ") + line + "\n";
        }
    }
    gcode += "; prusaslicer_config = end\n";
    const TempFile file{".gcode", gcode};

    const auto loaded =
        load_legacy_config(LegacyConfigSourceType::ConfigFile, file.path, presets.bundle);
    REQUIRE_FALSE(loaded.has_value());
    INFO(loaded.error());
    CHECK(loaded.error().find("written by PrusaSlicer 3.0") != std::string::npos);
}

TEST_CASE("A running Import Config refuses a second import", "[legacy_import_dialog]")
{
    // The shared guard is covered by "An import of legacy presets is busy until its report
    // closes"; Import Config has no report to review: its job result ends the import.
    LegacyImportSession session;
    const std::optional<std::size_t> config_import = session.start();
    REQUIRE(config_import);
    CHECK(session.busy());
    // A second Import Config (or any other import) does not start a job, so it opens no second
    // project; the menu items are disabled meanwhile.
    CHECK_FALSE(session.start());
    CHECK(session.is_current(*config_import));

    // The job result (a new project or an error) ends it.
    session.finished(*config_import);
    CHECK_FALSE(session.busy());
    CHECK_FALSE(session.is_current(*config_import));
    CHECK(session.start());
}
