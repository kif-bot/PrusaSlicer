#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/LegacyImport/LegacyImportReportModel.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

// The report dialog of an import of presets of PrusaSlicer 2.9 (File > Import), on plans made from
// the fixtures of the importer (legacy_2_9_7_datadir, legacy_2_9_7_bundle.ini).

namespace {

namespace fs = boost::filesystem;
namespace IO = Slic3r::Biz::Preset::IO;
using Slic3r::App::LegacyImport::LegacyImportReportModel;
using Slic3r::Biz::Preset::LegacyPresetImportEntry;
using Slic3r::Biz::Preset::LegacyPresetImportPlan;
using Slic3r::Biz::Preset::LegacyPresetImportResult;
using Slic3r::Biz::Preset::LegacyPresetImportSourceType;
using Slic3r::Biz::Preset::LegacyPresetKind;
using Slic3r::Biz::Preset::LegacyPresetSource;
using Outcome = LegacyPresetImportEntry::Outcome;

fs::path fixture(const std::string& name)
{
    return fs::path{TEST_DATA_DIR} / name;
}

/**
 * @brief The presets of the application, and empty folders of the user.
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
            result.user_config_path = (temp / "config").string();
            return result;
        }()
    };
    const Slic3r::Domain::Preset::Bundle bundle{IO::load_bundle(paths)};

    ~Presets()
    {
        boost::system::error_code error;
        fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), error);
        fs::remove_all(temp, error);
    }
};

const LegacyImportReportModel::Row&
row_of(const LegacyImportReportModel& model, const std::string& name)
{
    const auto it = std::ranges::find_if(
        model.rows(),
        [&](const LegacyImportReportModel::Row& row)
        { return model.entries().at(row.entry).name == name; }
    );
    REQUIRE(it != model.rows().end());
    return *it;
}

std::size_t count_entries(
    const LegacyImportReportModel& model,
    const std::function<bool(const LegacyPresetImportEntry&)>& predicate
)
{
    return std::ranges::count_if(model.entries(), predicate);
}

LegacyPresetImportEntry entry(LegacyPresetKind kind, const std::string& name, Outcome outcome)
{
    LegacyPresetImportEntry result;
    result.kind     = kind;
    result.name     = name;
    result.origin   = name + ".ini";
    result.outcome  = outcome;
    result.new_name = outcome == Outcome::Skipped ? std::string{} : name;
    return result;
}

} // namespace

TEST_CASE(
    "The report of an import of a legacy data directory counts its presets",
    "[legacy_import_dialog]"
)
{
    const Presets presets;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        LegacyPresetImportSourceType::DataDir,
        fixture("legacy_2_9_7_datadir"),
        presets.bundle
    )};
    const LegacyImportReportModel model{LegacyImportReportModel::from_plan(plan)};
    INFO(model.report_text());

    CHECK(model.mode() == LegacyImportReportModel::Mode::Plan);
    REQUIRE(model.rows().size() == plan.entries.size());
    REQUIRE(model.rows().size() == 19);

    const auto imported = [](const LegacyPresetImportEntry& e)
    { return e.outcome == Outcome::Imported || e.outcome == Outcome::Renamed; };
    const LegacyImportReportModel::Counts& counts = model.counts();
    CHECK(
        counts.presets
        == count_entries(
            model,
            [&](const LegacyPresetImportEntry& e)
            { return imported(e) && e.kind != LegacyPresetKind::PhysicalPrinter; }
        )
    );
    CHECK(
        counts.physical_printers
        == count_entries(
            model,
            [&](const LegacyPresetImportEntry& e)
            { return imported(e) && e.kind == LegacyPresetKind::PhysicalPrinter; }
        )
    );
    CHECK(
        counts.skipped
        == count_entries(
            model,
            [](const LegacyPresetImportEntry& e) { return e.outcome == Outcome::Skipped; }
        )
    );
    CHECK(counts.renamed == 0);
    CHECK(counts.failed == 0);
    CHECK(counts.printer_configs == plan.printer_configs.size());
    // Printers, prints, filaments and an SLA print of the fixture are imported; some are skipped
    // (an Ender-3, a print without a system parent, ...), see the tests of the importer.
    CHECK(counts.presets >= 8);
    CHECK(counts.physical_printers >= 1);
    CHECK(counts.skipped >= 2);
    CHECK(counts.printer_configs >= 1);
    CHECK(model.can_import());

    CHECK(
        model.summary()
        == "Presets to import: "
            + std::to_string(counts.presets)
            + " (renamed: 0), skipped: "
            + std::to_string(counts.skipped)
            + ", physical printers: "
            + std::to_string(counts.physical_printers)
            + ", printer configurations to add: "
            + std::to_string(counts.printer_configs)
            + "."
    );
    // No physical printer of the fixture has its password in the password store of the system.
    CHECK(model.password_hint().empty());
    CHECK(
        model.report_text() == Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)
    );

    const LegacyImportReportModel::Row& speed = row_of(model, "My Speed");
    CHECK(speed.kind == "Print");
    CHECK(speed.title == "My Speed");
    CHECK(speed.outcome == "To import");
    CHECK(speed.reason.starts_with("Based on \"0.20mm SPEED @MK4S 0.4\"."));
    // The compatibility that is not imported, and the approximated detour limit in percent.
    REQUIRE(speed.details.size() == 2);
    CHECK(speed.details[0].starts_with(
        "Not imported, the preset applies where its parent applies: compatible_printers_condition = "
    ));
    CHECK(
        speed.details[1].starts_with("approximated: avoid_crossing_perimeters_max_detour = 20% -> ")
    );
    CHECK(speed.problem);

    const LegacyImportReportModel::Row& own = row_of(model, "My Own Print");
    CHECK(own.outcome == "Skipped");
    CHECK(own.reason.starts_with("It does not inherit a system preset."));
    CHECK(own.problem);
}

TEST_CASE(
    "The report of an import of legacy presets shows only problems when filtered",
    "[legacy_import_dialog]"
)
{
    const Presets presets;
    LegacyImportReportModel model{LegacyImportReportModel::from_plan(
        Slic3r::Biz::Preset::plan_legacy_preset_import(
            LegacyPresetImportSourceType::DataDir,
            fixture("legacy_2_9_7_datadir"),
            presets.bundle
        )
    )};
    INFO(model.report_text());

    CHECK_FALSE(model.only_problems());
    CHECK(model.visible_row_count() == model.rows().size());

    model.set_only_problems(true);
    std::size_t problems = 0;
    for (std::size_t index = 0; index < model.rows().size(); ++index) {
        const LegacyImportReportModel::Row& row = model.rows()[index];
        const LegacyPresetImportEntry& e        = model.entries().at(row.entry);
        // A problem: not imported as it was, a value not imported as it was, or the compatibility
        // condition not imported.
        CHECK(
            row.problem
            == (e.outcome != Outcome::Imported
                || !e.values.issues.empty()
                || !e.compatibility.empty())
        );
        CHECK(model.row_visible(index) == row.problem);
        problems += row.problem ? 1 : 0;
    }
    CHECK(model.visible_row_count() == problems);
    CHECK(problems > 0);
    CHECK(problems < model.rows().size());
    // Its only loss is its compatibility condition: still a problem, still listed.
    const LegacyImportReportModel::Row& quality = row_of(model, "My Quality");
    CHECK(quality.outcome == "To import");
    REQUIRE(model.entries().at(quality.entry).values.issues.empty());
    REQUIRE_FALSE(model.entries().at(quality.entry).compatibility.empty());
    CHECK(quality.problem);
    CHECK(model.row_visible(static_cast<std::size_t>(&quality - model.rows().data())));
    // Imported as it was: not a problem, hidden by the filter.
    const auto as_it_was = std::ranges::find_if(
        model.rows(),
        [&](const LegacyImportReportModel::Row& row)
        {
            const LegacyPresetImportEntry& e = model.entries().at(row.entry);
            return e.kind != LegacyPresetKind::NotAPreset
                && e.outcome == Outcome::Imported
                && e.values.issues.empty()
                && e.compatibility.empty();
        }
    );
    REQUIRE(as_it_was != model.rows().end());
    CHECK_FALSE(as_it_was->problem);
    CHECK(as_it_was->outcome == "To import");
    CHECK_FALSE(model.row_visible(static_cast<std::size_t>(as_it_was - model.rows().begin())));

    model.set_only_problems(false);
    CHECK(model.visible_row_count() == model.rows().size());
}

TEST_CASE("The report of an import of a legacy config bundle", "[legacy_import_dialog]")
{
    const Presets presets;
    const LegacyImportReportModel model{LegacyImportReportModel::from_plan(
        Slic3r::Biz::Preset::plan_legacy_preset_import(
            LegacyPresetImportSourceType::ConfigBundle,
            fixture("legacy_2_9_7_bundle.ini"),
            presets.bundle
        )
    )};
    INFO(model.report_text());
    REQUIRE(model.rows().size() == 8);
    CHECK(model.can_import());
    // The section [presets] is listed, but it is no preset: neither skipped nor a problem.
    const LegacyImportReportModel::Row& section = row_of(model, "presets");
    CHECK(section.kind == "Section");
    CHECK_FALSE(section.problem);
    CHECK(
        model.counts().skipped
        == count_entries(
            model,
            [](const LegacyPresetImportEntry& e)
            { return e.outcome == Outcome::Skipped && e.kind != LegacyPresetKind::NotAPreset; }
        )
    );
    CHECK(row_of(model, "My Ender Print").problem);
    // The physical printer of the bundle has its password (exported from the password store).
    CHECK(model.counts().physical_printers == 1);
    CHECK(model.password_hint().empty());
}

TEST_CASE(
    "A legacy physical printer with a password in the password store gets a hint",
    "[legacy_import_dialog]"
)
{
    const Presets presets;
    const std::vector<LegacyPresetSource> sources{
        LegacyPresetSource{
            .kind   = LegacyPresetKind::PhysicalPrinter,
            .name   = "MK4S Digest",
            .origin = "physical_printer/MK4S Digest.ini",
            .ini =
                "host_type = prusalink\n"
                "preset_name = Original Prusa MK4S 0.4 nozzle\n"
                "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
                "print_host = 192.168.0.30\n"
                "printer_technology = FFF\n"
                "printhost_authorization_type = user\n"
                "printhost_password = stored\n"
                "printhost_user = maker\n",
        },
    };
    const LegacyImportReportModel model{LegacyImportReportModel::from_plan(
        Slic3r::Biz::Preset::plan_legacy_preset_import(
            sources,
            presets.bundle,
            Slic3r::Biz::Preset::read_legacy_system_presets(fixture("legacy_2_9_7_datadir"))
        )
    )};
    INFO(model.report_text());
    REQUIRE(model.rows().size() == 1);
    CHECK(model.counts().physical_printers == 1);
    CHECK(model.can_import());
    CHECK(
        model.password_hint()
        == "PrusaSlicer 2.9 kept the password of the physical printers \"MK4S Digest\" in the password store of the "
           "system, it is not imported. Enter the password again in the settings of the physical printer."
    );
    // The dropped password is a problem of the row.
    CHECK(model.rows().front().problem);
}

TEST_CASE("Nothing to import disables the import of legacy presets", "[legacy_import_dialog]")
{
    const Presets presets;
    // Presets that do not inherit a system preset are skipped.
    const std::vector<LegacyPresetSource> sources{
        LegacyPresetSource{
            .kind   = LegacyPresetKind::Print,
            .name   = "Mine",
            .origin = "print/Mine.ini",
            .ini    = "perimeters = 5\n"
        },
        LegacyPresetSource{
            .kind   = LegacyPresetKind::Filament,
            .name   = "Ours",
            .origin = "filament/Ours.ini",
            .ini    = "temperature = 200\n"
        },
    };
    const LegacyPresetImportPlan plan{
        Slic3r::Biz::Preset::plan_legacy_preset_import(sources, presets.bundle)
    };
    const LegacyImportReportModel model{LegacyImportReportModel::from_plan(plan)};
    INFO(model.report_text());
    REQUIRE(model.rows().size() == 2);
    CHECK(model.counts().skipped == 2);
    CHECK(model.counts().presets == 0);
    CHECK_FALSE(model.can_import());
}

TEST_CASE("The report of an imported legacy import is read only", "[legacy_import_dialog]")
{
    LegacyPresetImportResult result;
    result.entries = {
        entry(LegacyPresetKind::Print, "A", Outcome::Imported),
        entry(LegacyPresetKind::Filament, "B", Outcome::Renamed),
        entry(LegacyPresetKind::PhysicalPrinter, "C", Outcome::Imported),
        entry(LegacyPresetKind::Print, "D", Outcome::Skipped),
    };
    result.entries[1].new_name  = "B (2)";
    result.printer_configs_file = "printer_configs.json";

    LegacyImportReportModel model{LegacyImportReportModel::from_result(result, 2)};
    CHECK(model.mode() == LegacyImportReportModel::Mode::Result);
    CHECK_FALSE(model.can_import());
    CHECK_FALSE(model.has_failures());
    CHECK(row_of(model, "B").title == "B -> B (2)");
    CHECK(row_of(model, "B").outcome == "Imported, renamed");
    CHECK(model.counts().printer_configs == 2);
    CHECK(
        model.summary()
        == "Imported presets: 2 (renamed: 1), skipped: 1, failed: 0, physical printers: 1, printer configurations added: 2."
    );
    CHECK(
        model.result_notification_text()
        == "Imported 2 presets and 1 physical printer from PrusaSlicer 2.9 (1 skipped)"
    );

    // A preset file that could not be written, and the printer configurations not written.
    result.entries[0].outcome = Outcome::Failed;
    result.printer_configs_file.clear();
    model = LegacyImportReportModel::from_result(result, 2);
    CHECK(model.has_failures());
    CHECK(model.counts().printer_configs == 0);
    CHECK(row_of(model, "A").outcome == "Failed");
    CHECK(
        model.result_notification_text()
        == "Imported 1 preset and 1 physical printer from PrusaSlicer 2.9 (1 skipped, 1 failed)"
    );
}

TEST_CASE(
    "The report of an import of legacy presets is saved into a file",
    "[legacy_import_dialog]"
)
{
    const fs::path temp{fs::temp_directory_path() / fs::unique_path()};
    fs::create_directories(temp);
    const fs::path file{temp / "report.txt"};
    CHECK_FALSE(Slic3r::App::LegacyImport::write_report_file(file, "line 1\nline 2\n").has_value());
    boost::nowide::ifstream input(file.string(), std::ios::binary);
    std::ostringstream text;
    text << input.rdbuf();
    CHECK(text.str() == "line 1\nline 2\n");
    input.close();

    // A folder cannot be written as a file.
    CHECK(Slic3r::App::LegacyImport::write_report_file(temp, "text").has_value());

    boost::system::error_code error;
    fs::remove_all(temp, error);
}

TEST_CASE("The report of Import Config is one configuration row", "[legacy_import_dialog]")
{
    Slic3r::Biz::LegacyImportReport report;
    report.issues.push_back(
        {Slic3r::Biz::LegacyImportIssue::Kind::Approximated,
         "avoid_crossing_perimeters_max_detour",
         "20%",
         "avoid_crossing_perimeters_max_detour",
         "0",
         "No limit."}
    );
    report.issues.push_back(
        {Slic3r::Biz::LegacyImportIssue::Kind::Dropped,
         "post_process",
         "/usr/bin/true",
         {},
         {},
         "Not run."}
    );
    report.imported_keys = {"layer_height", "perimeters"};

    LegacyImportReportModel model{LegacyImportReportModel::from_config_report(report, "mk4s.ini")};
    CHECK(model.mode() == LegacyImportReportModel::Mode::Configuration);
    // Read only, nothing to confirm.
    CHECK_FALSE(model.can_import());
    CHECK(model.password_hint().empty());
    CHECK_FALSE(model.has_failures());
    REQUIRE(model.rows().size() == 1);
    const LegacyImportReportModel::Row& row = model.rows().front();
    CHECK(row.kind == "Configuration");
    CHECK(row.title == "mk4s.ini");
    CHECK(row.outcome == "Imported");
    CHECK(row.problem);
    CHECK(
        row.details
        == std::vector<std::string>{
            "approximated: avoid_crossing_perimeters_max_detour = 20% -> "
            "avoid_crossing_perimeters_max_detour = 0. No limit.",
            "not imported: post_process = /usr/bin/true. Not run."
        }
    );
    model.set_only_problems(true);
    CHECK(model.visible_row_count() == 1);

    CHECK(
        model.result_notification_text()
        == "Imported the configuration of mk4s.ini with 2 differences"
    );
    CHECK(model.summary() == "Imported the configuration of mk4s.ini with 2 differences.");
    CHECK(
        model.report_text()
        == "mk4s.ini: configuration: Imported.\n"
           "    approximated: avoid_crossing_perimeters_max_detour = 20% -> "
           "avoid_crossing_perimeters_max_detour = 0. No limit.\n"
           "    not imported: post_process = /usr/bin/true. Not run.\n"
    );

    SECTION("one difference")
    {
        report.issues.pop_back();
        CHECK(
            LegacyImportReportModel::from_config_report(report, "mk4s.ini")
                .result_notification_text()
            == "Imported the configuration of mk4s.ini with 1 difference"
        );
    }
    SECTION("no difference")
    {
        report.issues.clear();
        const LegacyImportReportModel same{
            LegacyImportReportModel::from_config_report(report, "mk4s.ini")
        };
        CHECK(same.result_notification_text() == "Imported the configuration of mk4s.ini");
        CHECK_FALSE(same.rows().front().problem);
        CHECK(same.rows().front().details.empty());
        CHECK(same.report_text() == "mk4s.ini: configuration: Imported.\n");
    }
}
