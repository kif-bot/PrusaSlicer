#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <boost/algorithm/string/replace.hpp>
#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/IO/UserPresetState.hpp"
#include "Slic3r/Biz/Preset/LegacyPresetImporter.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"

// Import of the presets of PrusaSlicer 2.9 (a data directory, a config bundle) as user presets.
// The fixtures legacy_2_9_7_datadir and legacy_2_9_7_bundle.ini are in the format PrusaSlicer 2.9.7
// writes (a preset file has the keys of its group; these have fewer, the importer reads a missing
// key as its 2.9.7 default). They inherit system presets that PrusaSlicer 3.0 has under the same
// name (the presets of the application, resources/presets), or under another name (see the tests of
// printers and renamed parents at the end).

namespace {

namespace fs = boost::filesystem;
namespace IO = Slic3r::Biz::Preset::IO;
using Slic3r::Biz::Preset::LegacyPresetImportEntry;
using Slic3r::Biz::Preset::LegacyPresetImportPlan;
using Slic3r::Biz::Preset::LegacyPresetKind;
using Slic3r::Biz::Preset::LegacyPresetSource;
using Outcome = LegacyPresetImportEntry::Outcome;
using Slic3r::Domain::Preset::Bundle;
using Slic3r::Domain::Preset::EvaluatedPrinterPreset;

fs::path fixture(const std::string& name)
{
    return fs::path{TEST_DATA_DIR} / name;
}

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

void write_file(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << text;
}

/**
 * @brief The preset folders of the application: its presets, and an empty user preset folder.
 */
struct PresetFolders
{
    const fs::path temp{fs::temp_directory_path() / fs::unique_path()};
    // The folder of the physical printers, as PhysicalPrinterStorage has it in a data directory.
    const fs::path physical_printers{temp / "physical_printer"};
    // The configuration folder of the user (the printer configurations) is a temporary one too.
    const IO::BundlePaths paths{[this] {
        IO::BundlePaths result{IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})};
        result.user_config_path = (temp / "config").string();
        return result;
    }()};

    ~PresetFolders()
    {
        boost::system::error_code error;
        fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), error);
        fs::remove_all(temp, error);
    }

    Bundle load() const { return IO::load_bundle(paths); }

    fs::path user_preset(const std::string& vendor, const std::string& repo, const std::string& file) const
    {
        return paths.user_preset_dir_path(vendor, repo) / file;
    }
};

const LegacyPresetImportEntry& entry_of(
    const std::vector<LegacyPresetImportEntry>& entries, LegacyPresetKind kind, const std::string& name
)
{
    const auto it = std::ranges::find_if(
        entries, [&](const LegacyPresetImportEntry& e) { return e.kind == kind && e.name == name; }
    );
    REQUIRE(it != entries.end());
    return *it;
}

const LegacyPresetImportPlan::Preset& planned_preset(const LegacyPresetImportPlan& plan, const std::string& name)
{
    const auto it = std::ranges::find_if(plan.presets, [&](const LegacyPresetImportPlan::Preset& p) {
        return plan.entries.at(p.entry).new_name == name;
    });
    REQUIRE(it != plan.presets.end());
    return *it;
}

const Slic3r::Biz::LegacyImportIssue* find_issue(const LegacyPresetImportEntry& entry, const std::string& key)
{
    const auto it = std::ranges::find_if(
        entry.values.issues, [&](const Slic3r::Biz::LegacyImportIssue& issue) { return issue.key == key; }
    );
    return it == entry.values.issues.end() ? nullptr : &*it;
}

/**
 * @brief A printer configuration made from a vendor template, with the given tool.
 */
Slic3r::Domain::Preset::HwPrinterConfig hw_config(
    const Bundle& bundle, const std::string& vendor, const std::string& template_id, const std::string& tool
)
{
    const auto& vendor_bundle = bundle.vendor_bundles.at(vendor);
    const auto* printer_template = vendor_bundle.vendor_data.find_printer_config_template_by_id(template_id);
    REQUIRE(printer_template != nullptr);
    Slic3r::Domain::Preset::HwPrinterConfigTemplate config_template{*printer_template};
    if (!tool.empty())
        config_template.tools = {Slic3r::Domain::Preset::HwToolConfigTemplate{.id = tool}};
    return Slic3r::Biz::Preset::HwConfigEvaluator{}.create_printer_config(config_template, vendor_bundle.vendor_data);
}

/**
 * @brief The evaluated presets of a printer configuration made from a vendor template, with the
 * given tool.
 */
std::vector<EvaluatedPrinterPreset> evaluate(
    const Bundle& bundle, const std::string& vendor, const std::string& template_id, const std::string& tool
)
{
    const auto& vendor_bundle = bundle.vendor_bundles.at(vendor);
    return Slic3r::Biz::Preset::PresetEvaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info}.evaluate(
        hw_config(bundle, vendor, template_id, tool)
    );
}

const Slic3r::Domain::Preset::EvaluatedPrintPreset* find_print(
    const std::vector<EvaluatedPrinterPreset>& printers, const std::string& name
)
{
    for (const EvaluatedPrinterPreset& printer : printers)
        for (const auto& print : printer.prints)
            if (print.preset.name == name)
                return &print;
    return nullptr;
}

const Slic3r::Domain::Preset::EvaluatedMaterialPreset* find_material(
    const std::vector<EvaluatedPrinterPreset>& printers, const std::string& name
)
{
    for (const EvaluatedPrinterPreset& printer : printers)
        for (const auto& print : printer.prints)
            for (const auto& tool_materials : print.materials)
                for (const auto& material : tool_materials)
                    if (material.preset.name == name)
                        return &material;
    return nullptr;
}

} // namespace

TEST_CASE("Legacy presets of a data directory are read by kind and name", "[legacy_preset_import]")
{
    const std::vector<LegacyPresetSource> sources{
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"))
    };
    std::vector<std::pair<LegacyPresetKind, std::string>> read;
    for (const LegacyPresetSource& source : sources) {
        read.emplace_back(source.kind, source.name);
        CHECK(source.error.empty());
        CHECK(source.ini.starts_with("# generated by PrusaSlicer 2.9.7"));
    }
    CHECK(
        read
        == std::vector<std::pair<LegacyPresetKind, std::string>>{
            {LegacyPresetKind::Print, "My Ender Print"},
            {LegacyPresetKind::Print, "My Fine Quality"},
            {LegacyPresetKind::Print, "My Own Print"},
            {LegacyPresetKind::Print, "My Quality"},
            {LegacyPresetKind::Print, "My Speed"},
            {LegacyPresetKind::Filament, "My Edge"},
            {LegacyPresetKind::Filament, "My MK4S PLA"},
            {LegacyPresetKind::Filament, "My PLA"},
            {LegacyPresetKind::Filament, "My Prusament"},
            {LegacyPresetKind::Filament, "My nGen"},
            {LegacyPresetKind::SlaPrint, "My Normal"},
            {LegacyPresetKind::SlaMaterial, "My Orange"},
            {LegacyPresetKind::Printer, "My Ender-3"},
            {LegacyPresetKind::Printer, "My MK3S 0.9"},
            {LegacyPresetKind::Printer, "My MK3S"},
            {LegacyPresetKind::Printer, "My MK4S"},
            {LegacyPresetKind::Printer, "My SL1S"},
            {LegacyPresetKind::PhysicalPrinter, "My Ender-3 OctoPi"},
            {LegacyPresetKind::PhysicalPrinter, "My MK3S Link"},
        }
    );
    CHECK_THROWS(Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir_missing")));
}

TEST_CASE("Legacy presets of a data directory are planned as user presets", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const Bundle bundle{folders.load()};
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), bundle
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.entries.size() == 19);
    // 8 presets, 3 printers (one with a tool print preset); see the tests of printers below.
    CHECK(plan.presets.size() == 12);
    // A physical printer; see the tests of physical printers below.
    CHECK(plan.physical_printers.size() == 1);

    const auto& speed = entry_of(plan.entries, LegacyPresetKind::Print, "My Speed");
    CHECK(speed.outcome == Outcome::Imported);
    CHECK(speed.new_name == "My Speed");
    CHECK(speed.parent_name == "0.20mm SPEED @MK4S 0.4");
    CHECK(speed.reason.empty());
    CHECK(speed.origin == (fixture("legacy_2_9_7_datadir") / "print" / "My Speed.ini").string());
    CHECK(
        speed.compatibility
        == "compatible_printers_condition = printer_notes=~/.*PRINTER_MODEL_MK4S.*/ and "
           "nozzle_diameter[0]==0.4 and printer_notes!~/.*HF_NOZZLE.*/"
    );
    // Q3: a detour limit in percent is imported as no limit.
    const Slic3r::Biz::LegacyImportIssue* detour{find_issue(speed, "avoid_crossing_perimeters_max_detour")};
    REQUIRE(detour != nullptr);
    CHECK(detour->kind == Slic3r::Biz::LegacyImportIssue::Kind::Approximated);
    CHECK(detour->original_value == "20%");
    CHECK(detour->new_value == "0");
    CHECK(speed.values.issues.size() == 1);

    const auto& pla = entry_of(plan.entries, LegacyPresetKind::Filament, "My PLA");
    CHECK(pla.outcome == Outcome::Imported);
    CHECK(pla.parent_name == "Prusament PLA @MK4S 0.4");
    CHECK(pla.values.issues.empty());

    const auto& normal = entry_of(plan.entries, LegacyPresetKind::SlaPrint, "My Normal");
    CHECK(normal.outcome == Outcome::Imported);
    CHECK(normal.parent_name == "0.05 Normal @SL1S");

    const auto& ender = entry_of(plan.entries, LegacyPresetKind::Print, "My Ender Print");
    CHECK(ender.outcome == Outcome::Skipped);
    CHECK(ender.new_name.empty());
    // PrusaSlicer 3.0 has no parent for it, and its condition admits only the Ender-3, which PrusaSlicer
    // 3.0 cannot create.
    CHECK(
        ender.reason
        == "Its parent preset \"0.20mm NORMAL @ENDER3\" has no counterpart in PrusaSlicer 3.0, and of the printers of this "
           "import it applies only to printers that PrusaSlicer 3.0 cannot create yet: \"My Ender-3\"."
    );

    const auto& own = entry_of(plan.entries, LegacyPresetKind::Print, "My Own Print");
    CHECK(own.outcome == Outcome::Skipped);
    CHECK(
        own.reason
        == "It does not inherit a system preset. Only presets based on a system preset of PrusaSlicer 3.0 "
           "are imported."
    );

    CHECK(entry_of(plan.entries, LegacyPresetKind::Printer, "My MK4S").outcome == Outcome::Imported);

    // The user preset is saved as PrusaSlicer 3.0 saves a preset changed from its parent: it
    // inherits the parent unconditionally, applies where a preset saved from it applies.
    const auto& speed_preset = planned_preset(plan, "My Speed");
    CHECK(speed_preset.vendor_id == "PrusaResearch");
    CHECK(speed_preset.preset.origin == Slic3r::Domain::Preset::PresetOrigin::User);
    CHECK(speed_preset.preset.kind == Slic3r::Domain::Preset::PresetKind::FdmPrint);
    REQUIRE(speed_preset.preset.variants.size() == 1);
    const auto& node = speed_preset.preset.variants.front();
    CHECK(node.name == "My Speed");
    CHECK(node.unconditional_inherits == std::vector<std::string>{"2YZI/rBnTv+CYYW2XgUzsA"});
    CHECK(std::get<std::string>(node.features.at(IO::FEATURE_BASED_ID)) == "2YZI/rBnTv+CYYW2XgUzsA");
    CHECK(std::get<std::string>(node.features.at(IO::FEATURE_BASED_ROOT_ID)) == "zGbKiYiTSXWPe28oGuRD+A");
    REQUIRE(node.condition.has_value());
    INFO(node.condition->expr_str);
    CHECK(node.condition->expr_str.find("MK4S") != std::string::npos);
    CHECK(node.condition->expr_str.find("tool.nozzle_high_flow") != std::string::npos);
    // The values the 2.9 preset sets that differ from the parent; an option PrusaSlicer 2.9 did not
    // have keeps the parent's.
    CHECK(node.values.contains("perimeters"));
    CHECK(node.values.contains("infill_speed"));
    CHECK_FALSE(node.values.contains("first_layer_solid_infill_speed"));
    // Not set by the 2.9 preset: an option of the print preset missing in the file, a value of a
    // 2.9 printer (the conversion puts the retraction of a single extruder into the print values).
    CHECK_FALSE(node.values.contains("first_layer_height"));
    CHECK_FALSE(node.values.contains("retract_length"));
    CHECK_FALSE(node.values.contains("inherits"));
    CHECK_FALSE(node.values.contains("compatible_printers_condition"));
    // The value the 2.9 preset sets as the parent has it is not stored.
    CHECK_FALSE(node.values.contains("layer_height"));

    const auto& pla_node = planned_preset(plan, "My PLA").preset.variants.front();
    CHECK(pla_node.unconditional_inherits == std::vector<std::string>{"jhtBeIpTQ7ynJJnVL2mFzQ"});
    CHECK(std::holds_alternative<double>(pla_node.values.at("retract_length")));
    CHECK(planned_preset(plan, "My Normal").vendor_id == "PrusaResearchSLA");
}

TEST_CASE("Imported legacy presets apply where their parents apply", "[legacy_preset_import]")
{
    const PresetFolders folders;
    {
        const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
            Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), folders.load()
        )};
        const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
        INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
        CHECK(result.files.size() == 12);
        CHECK(fs::exists(folders.user_preset("PrusaResearch", "prusa-research-fff", "print-My Speed.yaml")));
        CHECK(fs::exists(folders.user_preset("PrusaResearch", "prusa-research-fff", "filament-My PLA.yaml")));
        CHECK(fs::exists(folders.user_preset("PrusaResearchSLA", "prusa-research-sla", "sla-print-My Normal.yaml")));
    }
    // As after a restart of the application.
    const Bundle bundle{folders.load()};

    const auto mk4s = evaluate(bundle, "PrusaResearch", "mk4s", "0.4");
    const auto* speed = find_print(mk4s, "My Speed");
    REQUIRE(speed != nullptr);
    CHECK(speed->preset.origin == Slic3r::Domain::Preset::PresetOrigin::User);
    const auto& print = std::get<Slic3r::Domain::PrintSettings>(speed->preset.values);
    // Imported values.
    CHECK(print.items.opt("perimeters").get<int>() == 4);
    CHECK(print.items.opt("top_solid_layers").get<int>() == 6);
    CHECK(print.items.opt("infill_speed").get<double>() == Catch::Approx(180.));
    CHECK(print.items.opt("fill_density").get<Slic3r::Domain::Percentage>().value == Catch::Approx(25.));
    CHECK(print.items.opt("avoid_crossing_perimeters_max_detour").get<double>() == Catch::Approx(0.));
    // An option of PrusaSlicer 3.0 only: the value of the parent.
    CHECK(print.items.opt("first_layer_solid_infill_speed").get<Slic3r::Domain::FloatOrPercentage>().float_value()
          == Catch::Approx(100.));
    // Not in the 2.9 preset file: the value of the parent.
    CHECK(print.items.opt("first_layer_height").get<Slic3r::Domain::FloatOrPercentage>().float_value() == Catch::Approx(0.2));

    const auto* pla = find_material(mk4s, "My PLA");
    REQUIRE(pla != nullptr);
    const auto& filament = std::get<Slic3r::Domain::FilamentSettings>(pla->preset.values);
    CHECK(filament.items.opt("temperature").get<int>() == 220);
    CHECK(filament.items.opt("first_layer_temperature").get<int>() == 225);
    REQUIRE(filament.overrides.get("retract_length").has_value());
    CHECK(filament.overrides.get("retract_length")->get<double>() == Catch::Approx(0.6));
    CHECK_FALSE(filament.overrides.get("retract_lift").has_value());

    // Where the parents apply, and only there.
    for (const auto& [template_id, tool] : std::vector<std::pair<std::string, std::string>>{
             {"mk4s", "0.4"}, {"mk4s", "0.4HF"}, {"mk4s", "0.6"}, {"mini", ""}
         })
    {
        CAPTURE(template_id, tool);
        const auto printers = evaluate(bundle, "PrusaResearch", template_id, tool);
        REQUIRE_FALSE(printers.empty());
        CHECK((find_print(printers, "My Speed") != nullptr) == (find_print(printers, "0.20mm SPEED @MK4S 0.4") != nullptr));
        CHECK((find_material(printers, "My PLA") != nullptr) == (find_material(printers, "Prusament PLA @MK4S 0.4") != nullptr));
    }
    CHECK(find_print(evaluate(bundle, "PrusaResearch", "mk4s", "0.6"), "My Speed") == nullptr);
    CHECK(find_material(evaluate(bundle, "PrusaResearch", "mk4s", "0.4HF"), "My PLA") == nullptr);

    const auto sl1s = evaluate(bundle, "PrusaResearchSLA", "sl1s", "");
    const auto* normal = find_print(sl1s, "My Normal");
    REQUIRE(normal != nullptr);
    const auto& sla_print = std::get<Slic3r::Domain::SLAPrintSettings>(normal->preset.values);
    CHECK_FALSE(sla_print.items.opt("pad_enable").get<bool>());
    CHECK(find_print(evaluate(bundle, "PrusaResearchSLA", "sl1", ""), "My Normal") == nullptr);
}

TEST_CASE("Importing legacy presets again renames them", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    Slic3r::Biz::Preset::commit_legacy_preset_import(
        Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load()), folders.paths, folders.physical_printers
    );
    const fs::path first{folders.user_preset("PrusaResearch", "prusa-research-fff", "print-My Speed.yaml")};
    const std::string first_text{read_file(first)};

    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    const auto& speed = entry_of(plan.entries, LegacyPresetKind::Print, "My Speed");
    CHECK(speed.outcome == Outcome::Renamed);
    CHECK(speed.new_name == "My Speed (2)");
    CHECK(speed.reason == "A preset named \"My Speed\" exists already.");
    CHECK(entry_of(plan.entries, LegacyPresetKind::Filament, "My PLA").new_name == "My PLA (2)");

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    CHECK(result.files.size() == 12);
    CHECK(read_file(first) == first_text);
    CHECK(fs::exists(folders.user_preset("PrusaResearch", "prusa-research-fff", "print-My Speed (2).yaml")));

    const Bundle bundle{folders.load()};
    const auto mk4s = evaluate(bundle, "PrusaResearch", "mk4s", "0.4");
    CHECK(find_print(mk4s, "My Speed") != nullptr);
    CHECK(find_print(mk4s, "My Speed (2)") != nullptr);
}

TEST_CASE("Two legacy presets of the same name get different names", "[legacy_preset_import]")
{
    const PresetFolders folders;
    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    // E.g. a preset of a data directory and one of a config bundle; names are compared ignoring case.
    const auto speed = std::ranges::find_if(sources, [](const LegacyPresetSource& s) { return s.name == "My Speed"; });
    REQUIRE(speed != sources.end());
    LegacyPresetSource copy{*speed};
    copy.name = "my speed";
    sources.push_back(copy);

    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").new_name == "My Speed");
    const auto& renamed = entry_of(plan.entries, LegacyPresetKind::Print, "my speed");
    CHECK(renamed.outcome == Outcome::Renamed);
    CHECK(renamed.new_name == "my speed (2)");
    CHECK(plan.presets.size() == 13);
}

TEST_CASE("A legacy preset file is never replaced", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), folders.load()
    )};
    // A preset of the name saved after the plan was made.
    const fs::path existing{folders.user_preset("PrusaResearch", "prusa-research-fff", "print-My Speed.yaml")};
    write_file(existing, "kind: print\n");

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    const auto& speed = entry_of(result.entries, LegacyPresetKind::Print, "My Speed");
    CHECK(speed.outcome == Outcome::Failed);
    CHECK(speed.reason == "The preset file " + existing.string() + " exists already.");
    CHECK(read_file(existing) == "kind: print\n");
    CHECK(entry_of(result.entries, LegacyPresetKind::Filament, "My PLA").outcome == Outcome::Imported);
    CHECK(result.files.size() == 11);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
}

TEST_CASE("A broken legacy preset value is reported and does not stop the import", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const fs::path data_dir{folders.temp / "datadir"};
    write_file(data_dir / "print" / "My Speed.ini", read_file(fixture("legacy_2_9_7_datadir/print/My Speed.ini")));
    std::string broken{read_file(fixture("legacy_2_9_7_datadir/print/My Speed.ini"))};
    const std::string perimeters{"perimeters = 4"};
    broken.replace(broken.find(perimeters), perimeters.size(), "perimeters = three");
    write_file(data_dir / "print" / "My Broken Speed.ini", broken);
    write_file(data_dir / "print" / "My Unreadable Speed.ini", "this line is not a key = value line\nperimeters\n");
    write_file(data_dir / "filament" / "My PLA.ini", read_file(fixture("legacy_2_9_7_datadir/filament/My PLA.ini")));

    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(data_dir), folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.entries.size() == 4);

    const auto& broken_entry = entry_of(plan.entries, LegacyPresetKind::Print, "My Broken Speed");
    CHECK(broken_entry.outcome == Outcome::Imported);
    const Slic3r::Biz::LegacyImportIssue* issue{find_issue(broken_entry, "perimeters")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Slic3r::Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(issue->original_value == "three");
    CHECK(issue->reason == "The value cannot be read, the value of the parent preset is used.");
    // The parent's value is used.
    const auto& broken_node = planned_preset(plan, "My Broken Speed").preset.variants.front();
    CHECK_FALSE(broken_node.values.contains("perimeters"));
    CHECK(broken_node.values.contains("top_solid_layers"));

    const auto& unreadable = entry_of(plan.entries, LegacyPresetKind::Print, "My Unreadable Speed");
    CHECK(unreadable.outcome == Outcome::Skipped);
    CHECK(unreadable.reason.starts_with("The preset cannot be read: "));

    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Filament, "My PLA").outcome == Outcome::Imported);
}

TEST_CASE("Legacy presets of a config bundle are planned as user presets", "[legacy_preset_import]")
{
    const std::vector<LegacyPresetSource> sources{
        Slic3r::Biz::Preset::read_legacy_config_bundle(fixture("legacy_2_9_7_bundle.ini"))
    };
    std::vector<std::pair<LegacyPresetKind, std::string>> read;
    for (const LegacyPresetSource& source : sources)
        read.emplace_back(source.kind, source.name);
    CHECK(
        read
        == std::vector<std::pair<LegacyPresetKind, std::string>>{
            {LegacyPresetKind::Print, "My Ender Print"},
            {LegacyPresetKind::Print, "My Speed"},
            {LegacyPresetKind::Filament, "My PLA"},
            {LegacyPresetKind::Filament, "My MK4S PLA"},
            {LegacyPresetKind::SlaPrint, "My Normal"},
            {LegacyPresetKind::Printer, "My MK4S"},
            {LegacyPresetKind::PhysicalPrinter, "My MK4S Link"},
            {LegacyPresetKind::NotAPreset, "presets"},
        }
    );
    const std::string bundle_file{fixture("legacy_2_9_7_bundle.ini").string()};
    CHECK(sources[1].origin == bundle_file + " [print:My Speed]");
    // The section has the version of PrusaSlicer which wrote the bundle, for the migration.
    CHECK(sources[1].ini.starts_with("# generated by PrusaSlicer 2.9.7"));

    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.entries.size() == 8);
    // 4 presets and a printer (its retraction is the one of its tool print preset).
    CHECK(plan.presets.size() == 5);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Filament, "My PLA").outcome == Outcome::Imported);
    CHECK(entry_of(plan.entries, LegacyPresetKind::SlaPrint, "My Normal").outcome == Outcome::Imported);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Ender Print").outcome == Outcome::Skipped);
    // The physical printer for the printer of the bundle, with the password of the bundle (PrusaSlicer
    // 2.x exports it from the password store of the system).
    const auto& physical = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My MK4S Link");
    CHECK(physical.outcome == Outcome::Imported);
    CHECK(physical.parent_name == "My MK4S");
    CHECK(
        physical.reason
        == "Its printer configuration is \"My MK4S\" of the printer \"My MK4S\" of the import. Its print host: host_type = "
           "prusalink, print_host = 192.168.0.10, printhost_authorization_type = user, printhost_user = maker, "
           "printhost_password = (set)."
    );
    REQUIRE(plan.physical_printers.size() == 1);
    const auto& link = plan.physical_printers.front().printer;
    const auto& upload = std::get<Slic3r::Biz::PhysicalPrinter::PrinterUpload>(link.payload);
    CHECK(upload.auth_type == Slic3r::Domain::PrintHostAuthType::Digest);
    CHECK(upload.username == "maker");
    CHECK(upload.password == "Pw4-Link-9q");
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    CHECK(report.find("Pw4-Link-9q") == std::string::npos);
    const auto& presets = entry_of(plan.entries, LegacyPresetKind::NotAPreset, "presets");
    CHECK(presets.outcome == Outcome::Skipped);
    CHECK(presets.origin == bundle_file + " [presets]");

    // The same user presets as from a data directory.
    const LegacyPresetImportPlan data_dir_plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), folders.load()
    )};
    for (const std::string name : {"My Speed", "My PLA", "My Normal"}) {
        CAPTURE(name);
        const auto& from_bundle = planned_preset(plan, name).preset.variants.front();
        const auto& from_data_dir = planned_preset(data_dir_plan, name).preset.variants.front();
        CHECK(from_bundle.values == from_data_dir.values);
        CHECK(from_bundle.unconditional_inherits == from_data_dir.unconditional_inherits);
        CHECK(from_bundle.condition->expr_str == from_data_dir.condition->expr_str);
    }
}

TEST_CASE("A section of a legacy config bundle that cannot be read does not stop the others", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const fs::path bundle_file{folders.temp / "bundle.ini"};
    write_file(
        bundle_file,
        "# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"
        "\n"
        "[vendor]\n"
        "name = Prusa Research\n"
        "config_version = 2.3.0\n"
        "\n"
        "[printer_model:MK4S]\n"
        "name = Original Prusa MK4S\n"
        "\n"
        "[printer_model:MINI]\n"
        "name = Original Prusa MINI && MINI+\n"
        "\n"
        "[print:My Broken Print]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "this line is not a key value pair\n"
        "\n"
        "[print:My Speed]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 4\n"
    );
    const auto sources = Slic3r::Biz::Preset::read_legacy_config_bundle(bundle_file);
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.entries.size() == 4);
    const auto& vendor = entry_of(plan.entries, LegacyPresetKind::NotAPreset, "vendor");
    CHECK(vendor.outcome == Outcome::Skipped);
    CHECK(
        vendor.reason
        == "Not a preset: it describes the vendor profiles or the selected presets of PrusaSlicer 2.x."
    );
    const auto& models = entry_of(plan.entries, LegacyPresetKind::NotAPreset, "printer_model");
    CHECK(models.origin == bundle_file.string() + " [printer_model:MK4S], [printer_model:MINI]");
    const auto& broken = entry_of(plan.entries, LegacyPresetKind::Print, "My Broken Print");
    CHECK(broken.outcome == Outcome::Skipped);
    CHECK(broken.reason.starts_with("The preset cannot be read: "));
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
    CHECK_THROWS(Slic3r::Biz::Preset::read_legacy_config_bundle(folders.temp / "missing.ini"));
}

TEST_CASE("A legacy preset name becomes a valid preset and file name", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const fs::path bundle_file{folders.temp / "bundle.ini"};
    // A section name of a config bundle may hold characters that a preset name cannot, a path
    // separator among them.
    write_file(
        bundle_file,
        "# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"
        "\n"
        "[print:../../Outside]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 4\n"
        "\n"
        "[print:My Speed: 0.4/0.6]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 5\n"
        "\n"
        "[print:My Speed_ 0.4_0.6]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 6\n"
        "\n"
        "[print:- default -]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 7\n"
    );
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_config_bundle(bundle_file), folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));

    const auto& outside = entry_of(plan.entries, LegacyPresetKind::Print, "../../Outside");
    CHECK(outside.outcome == Outcome::Renamed);
    CHECK(outside.new_name == ".._.._Outside");
    CHECK(outside.reason == "A preset name cannot have the characters <>[]:/\\|?*\"@ or control characters.");
    const auto& slash = entry_of(plan.entries, LegacyPresetKind::Print, "My Speed: 0.4/0.6");
    CHECK(slash.new_name == "My Speed_ 0.4_0.6");
    // The name it gets is the name of the next preset, which is numbered.
    const auto& next = entry_of(plan.entries, LegacyPresetKind::Print, "My Speed_ 0.4_0.6");
    CHECK(next.outcome == Outcome::Renamed);
    CHECK(next.new_name == "My Speed_ 0.4_0.6 (2)");
    const auto& reserved = entry_of(plan.entries, LegacyPresetKind::Print, "- default -");
    CHECK(reserved.outcome == Outcome::Skipped);
    CHECK(reserved.reason == "Its name cannot be the name of a preset of PrusaSlicer 3.0.");

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    REQUIRE(result.files.size() == 3);
    const fs::path folder{folders.paths.user_preset_dir_path("PrusaResearch", "prusa-research-fff")};
    for (const std::string& file : result.files)
        CHECK(fs::path{file}.parent_path() == folder);
    CHECK(fs::exists(folder / "print-.._.._Outside.yaml"));
}

TEST_CASE("The legacy preset import report lists each preset and its issues", "[legacy_preset_import]")
{
    LegacyPresetImportEntry imported{
        .kind          = LegacyPresetKind::Print,
        .name          = "My Speed",
        .origin        = "print/My Speed.ini",
        .outcome       = Outcome::Renamed,
        .reason        = "A preset named \"My Speed\" exists already.",
        .new_name      = "My Speed (2)",
        .parent_name   = "0.20mm SPEED @MK4S 0.4",
        .compatibility = "compatible_printers_condition = nozzle_diameter[0]==0.4",
    };
    imported.values.issues.push_back(Slic3r::Biz::LegacyImportIssue{
        Slic3r::Biz::LegacyImportIssue::Kind::Approximated,
        "avoid_crossing_perimeters_max_detour",
        "20%",
        "avoid_crossing_perimeters_max_detour",
        "0",
        "PrusaSlicer 3.0 has no detour limit in percent. 0 (no limit) is used."
    });
    const LegacyPresetImportEntry skipped{
        .kind    = LegacyPresetKind::Printer,
        .name    = "My Ender-3",
        .origin  = "printer/My Ender-3.ini",
        .outcome = Outcome::Skipped,
        .reason  = "PrusaSlicer 3.0 cannot create this printer yet: PrusaSlicer 3.0 has no printer model \"ENDER3\".",
    };
    CHECK(
        Slic3r::Biz::Preset::format_legacy_preset_import_report({imported, skipped})
        == "print/My Speed.ini: print \"My Speed\": renamed as \"My Speed (2)\", based on \"0.20mm SPEED @MK4S 0.4\". "
           "A preset named \"My Speed\" exists already.\n"
           "    Not imported, the preset applies where its parent applies: compatible_printers_condition = "
           "nozzle_diameter[0]==0.4\n"
           "    approximated: avoid_crossing_perimeters_max_detour = 20% -> avoid_crossing_perimeters_max_detour = 0. "
           "PrusaSlicer 3.0 has no detour limit in percent. 0 (no limit) is used.\n"
           "printer/My Ender-3.ini: printer \"My Ender-3\": skipped. PrusaSlicer 3.0 cannot create this printer yet: "
           "PrusaSlicer 3.0 has no printer model \"ENDER3\".\n"
    );
}

TEST_CASE("A legacy print preset is imported from INI text without a printer technology", "[legacy_preset_import]")
{
    const std::string ini{read_file(fixture("legacy_2_9_7_datadir/print/My Speed.ini"))};
    const Slic3r::Biz::LegacyConfigImport imported{
        Slic3r::Biz::import_legacy_config_ini(ini, Slic3r::Domain::PrinterTechnology::FFF)
    };
    const auto& fdm = std::get<Slic3r::Domain::ConfigPackFDM>(imported.config);
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 4);
    CHECK(imported.report.preset_keys == std::vector<std::string>{"compatible_printers", "compatible_printers_condition", "inherits"});
    // A file without a printer technology cannot be imported alone.
    CHECK_THROWS(Slic3r::Biz::import_legacy_config_file(fixture("legacy_2_9_7_datadir/print/My Speed.ini").string()));
}

namespace {

const std::string generated_by{"# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"};

LegacyPresetSource source_of(LegacyPresetKind kind, const std::string& name, const std::string& ini)
{
    return LegacyPresetSource{.kind = kind, .name = name, .origin = name + ".ini", .ini = generated_by + ini};
}

// The planned preset of a single source, which has to be imported.
const LegacyPresetImportPlan::Preset& single_preset(const LegacyPresetImportPlan& plan)
{
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.presets.size() == 1);
    return plan.presets.front();
}

} // namespace

TEST_CASE("A legacy preset is converted on top of the values of its parent", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const Bundle bundle{folders.load()};
    // A percent extrusion width of a preset without a layer height is relative to the layer height
    // of the parent (0.2 mm), as 2.9 computes it from the layer height the preset inherits.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Print,
            "My Wide Speed",
            "inherits = 0.20mm SPEED @MK4S 0.4\nperimeter_extrusion_width = 160%\nsupport_material_auto = 1\n"
        )},
        bundle
    )};
    const auto& node = single_preset(plan).preset.variants.front();
    CHECK(node.values.contains("perimeter_extrusion_width"));
    CHECK(node.values.contains("support_material"));
    CHECK_FALSE(node.values.contains("layer_height"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 1);

    const auto printers = evaluate(folders.load(), "PrusaResearch", "mk4s", "0.4");
    const auto* parent = find_print(printers, "0.20mm SPEED @MK4S 0.4");
    const auto* imported = find_print(printers, "My Wide Speed");
    REQUIRE(parent != nullptr);
    REQUIRE(imported != nullptr);
    const auto& print = std::get<Slic3r::Domain::PrintSettings>(imported->preset.values);
    CHECK(print.items.opt("perimeter_extrusion_width").get<Slic3r::Domain::FloatOrPercentage>().float_value()
          == Catch::Approx(0.32));
    // The parent has supports for enforcers only (2.9: supports on, not automatic): automatic
    // supports of the preset turn them on everywhere.
    const auto& parent_print = std::get<Slic3r::Domain::PrintSettings>(parent->preset.values);
    CHECK(parent_print.items.opt("support_material").get<Slic3r::Domain::SupportMode>()
          == Slic3r::Domain::SupportMode::EnforcersOnly);
    CHECK(print.items.opt("support_material").get<Slic3r::Domain::SupportMode>()
          == Slic3r::Domain::SupportMode::Everywhere);
}

TEST_CASE("A legacy preset value that cannot be read keeps the value of the parent", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const Bundle bundle{folders.load()};
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
             LegacyPresetKind::Filament,
             "My Broken Flex",
             "inherits = Fiberlogy FiberFlex 40D@MK4S 0.4\nfilament_retract_length = short\ntemperature = 215\n"
         ),
         source_of(
             LegacyPresetKind::Print,
             "My Broken Speed",
             "inherits = 0.20mm SPEED @MK4S 0.4\nfirst_layer_infill_speed = fast\nperimeters = 5\n"
         )},
        bundle
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.presets.size() == 2);

    // The override of the parent stays enabled with its value.
    const auto& flex = entry_of(plan.entries, LegacyPresetKind::Filament, "My Broken Flex");
    const Slic3r::Biz::LegacyImportIssue* retract{find_issue(flex, "filament_retract_length")};
    REQUIRE(retract != nullptr);
    CHECK(retract->kind == Slic3r::Biz::LegacyImportIssue::Kind::Invalid);
    const auto& flex_node = planned_preset(plan, "My Broken Flex").preset.variants.front();
    CHECK_FALSE(flex_node.values.contains("retract_length"));
    CHECK(flex_node.values.contains("temperature"));

    // Not the value derived from a default (first_layer_solid_infill_speed from
    // first_layer_infill_speed).
    const auto& speed = entry_of(plan.entries, LegacyPresetKind::Print, "My Broken Speed");
    REQUIRE(find_issue(speed, "first_layer_infill_speed") != nullptr);
    const auto& speed_node = planned_preset(plan, "My Broken Speed").preset.variants.front();
    CHECK_FALSE(speed_node.values.contains("first_layer_solid_infill_speed"));
    CHECK(speed_node.values.contains("perimeters"));

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    REQUIRE(result.files.size() == 2);
    const Bundle saved{folders.load()};
    const auto printers = evaluate(saved, "PrusaResearch", "mk4s", "0.4");
    const auto* parent = find_material(printers, "Fiberlogy FiberFlex 40D@MK4S 0.4");
    const auto* imported = find_material(printers, "My Broken Flex");
    REQUIRE(parent != nullptr);
    REQUIRE(imported != nullptr);
    const auto& parent_filament = std::get<Slic3r::Domain::FilamentSettings>(parent->preset.values);
    const auto& imported_filament = std::get<Slic3r::Domain::FilamentSettings>(imported->preset.values);
    REQUIRE(parent_filament.overrides.get("retract_length").has_value());
    CHECK(parent_filament.overrides.get("retract_length")->get<double>() == Catch::Approx(2.2));
    CHECK(imported_filament.overrides.get("retract_length") == parent_filament.overrides.get("retract_length"));
    CHECK(imported_filament.items.opt("temperature").get<int>() == 215);
    const auto* speed_print = find_print(printers, "My Broken Speed");
    REQUIRE(speed_print != nullptr);
    CHECK(std::get<Slic3r::Domain::PrintSettings>(speed_print->preset.values)
              .items.opt("first_layer_solid_infill_speed")
              .get<Slic3r::Domain::FloatOrPercentage>()
              .float_value()
          == Catch::Approx(100.));
}

TEST_CASE("A legacy filament value of the printer settings of 3.0 is reported as not imported", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Filament,
            "My Loaded PLA",
            "inherits = Prusament PLA @MK4S 0.4\nfilament_load_time = 15\nfilament_unload_time = 12\ntemperature = 215\n"
        )},
        folders.load()
    )};
    const auto& entry = plan.entries.front();
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    CHECK(entry.outcome == Outcome::Imported);
    for (const std::string key : {"filament_load_time", "filament_unload_time"}) {
        CAPTURE(key);
        const Slic3r::Biz::LegacyImportIssue* issue{find_issue(entry, key)};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Slic3r::Biz::LegacyImportIssue::Kind::Dropped);
        CHECK(issue->original_value.empty() == false);
        CHECK(issue->reason.find("printer settings") != std::string::npos);
        CHECK(std::ranges::find(entry.values.imported_keys, key) == entry.values.imported_keys.end());
    }
    const auto& node = single_preset(plan).preset.variants.front();
    CHECK_FALSE(node.values.contains("filament_change_time"));
}

TEST_CASE("A legacy preset inherits its parent as evaluated where the user selects it", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // The user has an MK4S with a 0.4 nozzle. There the filament root "Fiberlogy FiberFlex 40D"
    // evaluates through two unnamed variants of its own (MK4S, 0.4: the volumetric speed limit) and
    // gets its name from a named variant of the preset it inherits, "*FLEX* @MK4S 0.4".
    Bundle bundle{folders.load()};
    auto mk4s = hw_config(bundle, "PrusaResearch", "mk4s", "0.4");
    mk4s.id = "my-mk4s";
    bundle.printer_configs.emplace(mk4s.id, mk4s);
    const std::string parent_name{"Fiberlogy FiberFlex 40D@MK4S 0.4"};
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Filament, "My FiberFlex", "inherits = " + parent_name + "\ntemperature = 225\n"),
         // The name of the root is the name of no evaluated preset.
         source_of(LegacyPresetKind::Filament, "My Root FiberFlex", "inherits = Fiberlogy FiberFlex 40D\ntemperature = 225\n")},
        bundle
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& root = entry_of(plan.entries, LegacyPresetKind::Filament, "My Root FiberFlex");
    CHECK(root.outcome == Outcome::Skipped);
    CHECK(
        root.reason
        == "PrusaSlicer 3.0 has a preset named \"Fiberlogy FiberFlex 40D\", but offers it on none of its printer "
           "models: it has no parent to inherit."
    );
    const auto& planned = single_preset(plan);
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    REQUIRE(result.files.size() == 1);

    const Bundle saved{folders.load()};
    const auto printers = evaluate(saved, "PrusaResearch", "mk4s", "0.4");
    const auto* parent = find_material(printers, parent_name);
    const auto* imported = find_material(printers, "My FiberFlex");
    REQUIRE(parent != nullptr);
    REQUIRE(imported != nullptr);
    // The deepest node of the parent, an unnamed variant.
    CHECK(std::get<std::string>(planned.preset.variants.front().features.at(IO::FEATURE_BASED_ID)) == parent->preset.id);
    CHECK(planned.preset.variants.front().unconditional_inherits == std::vector<std::string>{parent->preset.id});
    const auto& filament = std::get<Slic3r::Domain::FilamentSettings>(imported->preset.values);
    CHECK(filament.items.opt("filament_max_volumetric_speed").get<double>() == Catch::Approx(3.5));
    CHECK(filament.items.opt("temperature").get<int>() == 225);
    for (const auto& [template_id, tool] : std::vector<std::pair<std::string, std::string>>{
             {"mk4s", "0.4"}, {"mk4s", "0.4HF"}, {"mk4s", "0.6"}, {"mini", ""}
         })
    {
        CAPTURE(template_id, tool);
        const auto others = evaluate(saved, "PrusaResearch", template_id, tool);
        CHECK((find_material(others, "My FiberFlex") != nullptr) == (find_material(others, parent_name) != nullptr));
    }
}

TEST_CASE("A broken section header of a legacy config bundle is a section of its own", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const fs::path bundle_file{folders.temp / "bundle.ini"};
    write_file(
        bundle_file,
        generated_by
            + "\n"
              "[print:My Speed]\n"
              "inherits = 0.20mm SPEED @MK4S 0.4\n"
              "perimeters = 4\n"
              "\n"
              "[print:Broken\n"
              "inherits = 0.20mm SPEED @MK4S 0.4\n"
              "perimeters = 9\n"
    );
    const auto sources = Slic3r::Biz::Preset::read_legacy_config_bundle(bundle_file);
    REQUIRE(sources.size() == 2);
    CHECK(sources[0].ini.find("perimeters = 9") == std::string::npos);
    CHECK_FALSE(sources[1].error.empty());
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.entries.size() == 2);
    CHECK(plan.entries[0].outcome == Outcome::Imported);
    CHECK(plan.entries[1].outcome == Outcome::Skipped);
    CHECK(plan.entries[1].reason.starts_with("The preset cannot be read: "));
    const auto& node = single_preset(plan).preset.variants.front();
    CHECK(node.values.contains("perimeters"));
}

TEST_CASE("A long legacy preset name is shortened to a file name when numbered", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // The longest name of a print preset file ("print-" + name + ".yaml" is 255 bytes).
    const std::string name(255 - 6 - 5, 'x');
    const std::vector<LegacyPresetSource> sources{
        source_of(LegacyPresetKind::Print, name, "inherits = 0.20mm SPEED @MK4S 0.4\nperimeters = 4\n")
    };
    const auto first = Slic3r::Biz::Preset::commit_legacy_preset_import(
        Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load()), folders.paths, folders.physical_printers
    );
    REQUIRE(first.files.size() == 1);
    CHECK(first.entries.front().new_name == name);

    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    const auto& entry = plan.entries.front();
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    CHECK(entry.outcome == Outcome::Renamed);
    CHECK(entry.new_name == name.substr(0, name.size() - 4) + " (2)");
    CHECK(entry.reason.find("too long") != std::string::npos);
    const auto second = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    REQUIRE(second.files.size() == 1);
    CHECK(fs::path{second.files.front()}.filename().string().size() == 255);
}

TEST_CASE("A published preset file never replaces a file", "[legacy_preset_import]")
{
    using Slic3r::Biz::Preset::PublishMethod;
    for (const PublishMethod method : {PublishMethod::HardLink, PublishMethod::Rename, PublishMethod::Copy}) {
        CAPTURE(static_cast<int>(method));
        const PresetFolders folders;
        const fs::path staged{folders.temp / ".staged"};
        const fs::path target{folders.temp / "print-My Speed.yaml"};
        write_file(staged, "new\n");
        write_file(target, "old\n");
        CHECK_THROWS(Slic3r::Biz::Preset::publish_new_file(staged, target, method));
        CHECK(read_file(target) == "old\n");
        CHECK(fs::exists(staged));

        fs::remove(target);
        Slic3r::Biz::Preset::publish_new_file(staged, target, method);
        CHECK(read_file(target) == "new\n");
        CHECK_FALSE(fs::exists(staged));
    }
}

namespace {

// The print of the evaluated presets of an MK4S with a 0.4 nozzle.
const Slic3r::Domain::PrintSettings& print_of(const std::vector<EvaluatedPrinterPreset>& printers, const std::string& name)
{
    const auto* print = find_print(printers, name);
    REQUIRE(print != nullptr);
    return std::get<Slic3r::Domain::PrintSettings>(print->preset.values);
}

const std::string speed_parent{"0.20mm SPEED @MK4S 0.4"};

} // namespace

TEST_CASE("A legacy brim width or type is imported as 2.9 combined them", "[legacy_preset_import]")
{
    using Slic3r::Domain::BrimType;
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Print, "My Brim", "inherits = " + speed_parent + "\nbrim_width = 8\n"),
         source_of(LegacyPresetKind::Print, "My Brim Type", "inherits = " + speed_parent + "\nbrim_type = outer_only\n"),
         source_of(LegacyPresetKind::Print, "My No Brim", "inherits = " + speed_parent + "\nperimeters = 5\n")},
        folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.presets.size() == 3);
    const auto& no_brim = planned_preset(plan, "My No Brim").preset.variants.front();
    CHECK_FALSE(no_brim.values.contains("brim_type"));
    CHECK_FALSE(no_brim.values.contains("brim_width"));
    CHECK_FALSE(planned_preset(plan, "My Brim Type").preset.variants.front().values.contains("brim_type"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 3);

    const auto printers = evaluate(folders.load(), "PrusaResearch", "mk4s", "0.4");
    // The parent has no brim: 2.9 had an outer brim of width 0.
    CHECK(print_of(printers, speed_parent).items.opt("brim_type").get<BrimType>() == BrimType::NoBrim);
    // A width turns the outer brim on.
    const auto& brim = print_of(printers, "My Brim");
    CHECK(brim.items.opt("brim_type").get<BrimType>() == BrimType::OuterOnly);
    CHECK(brim.items.opt("brim_width").get<double>() == Catch::Approx(8.));
    // A type alone does not: the width is 0 in 2.9.
    CHECK(print_of(printers, "My Brim Type").items.opt("brim_type").get<BrimType>() == BrimType::NoBrim);
    CHECK(print_of(printers, "My No Brim").items.opt("brim_type").get<BrimType>() == BrimType::NoBrim);
}

namespace {

// Gives the system print preset of the id a value (a test bundle), an extrusion width in percent (of the nozzle diameter in
// PrusaSlicer 3.0); the shipped presets have none.
void set_value(Bundle& bundle, const std::string& id, const std::string& key, const Slic3r::Domain::Preset::PresetValue& value)
{
    std::function<bool(Slic3r::Domain::Preset::PresetNode&)> set = [&](Slic3r::Domain::Preset::PresetNode& node) {
        if (node.id == id) {
            node.values[key] = value;
            return true;
        }
        return std::ranges::any_of(node.variants, set);
    };
    auto& roots = bundle.vendor_bundles.at("PrusaResearch").presets.at(Slic3r::Domain::Preset::PresetKind::FdmPrint);
    REQUIRE(std::ranges::any_of(roots, set));
}

void set_percent_width(Bundle& bundle, const std::string& id, double percent)
{
    set_value(bundle, id, "perimeter_extrusion_width", Slic3r::Domain::Percentage{percent});
}

} // namespace

TEST_CASE("An omitted legacy extrusion width keeps the width of the parent", "[legacy_preset_import]")
{
    const PresetFolders folders;
    Bundle bundle{folders.load()};
    set_percent_width(bundle, "2YZI/rBnTv+CYYW2XgUzsA", 150.);
    // Only the layer height: a width in percent of the layer height in 2.x would change.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Print, "My Thick Speed", "inherits = " + speed_parent + "\nlayer_height = 0.25\n")},
        bundle
    )};
    const auto& node = single_preset(plan).preset.variants.front();
    CHECK(node.values.contains("layer_height"));
    CHECK_FALSE(node.values.contains("perimeter_extrusion_width"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 1);

    Bundle saved{folders.load()};
    set_percent_width(saved, "2YZI/rBnTv+CYYW2XgUzsA", 150.);
    const auto printers = evaluate(saved, "PrusaResearch", "mk4s", "0.4");
    const auto width = print_of(printers, "My Thick Speed").items.opt("perimeter_extrusion_width").get<Slic3r::Domain::FloatOrPercentage>();
    CHECK(width == print_of(printers, speed_parent).items.opt("perimeter_extrusion_width").get<Slic3r::Domain::FloatOrPercentage>());
    CHECK(width.is_percentage());
    CHECK(print_of(printers, "My Thick Speed").items.opt("layer_height").get<double>() == Catch::Approx(0.25));
}

TEST_CASE("A legacy enum value the parser rewrites keeps the value of the parent", "[legacy_preset_import]")
{
    using Slic3r::Domain::EnsureVerticalShellThickness;
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Print,
            "My Shell Speed",
            "inherits = " + speed_parent + "\nensure_vertical_shell_thickness = broken\nperimeters = 5\n"
        )},
        folders.load()
    )};
    const auto& entry = plan.entries.front();
    const Slic3r::Biz::LegacyImportIssue* issue{find_issue(entry, "ensure_vertical_shell_thickness")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Slic3r::Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(issue->reason == "The value cannot be read, the value of the parent preset is used.");
    CHECK(issue->new_key.empty());
    CHECK(issue->new_value.empty());
    CHECK_FALSE(single_preset(plan).preset.variants.front().values.contains("ensure_vertical_shell_thickness"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 1);

    const auto printers = evaluate(folders.load(), "PrusaResearch", "mk4s", "0.4");
    const auto parent = print_of(printers, speed_parent).items.opt("ensure_vertical_shell_thickness").get<EnsureVerticalShellThickness>();
    CHECK(parent == EnsureVerticalShellThickness::Enabled);
    CHECK(print_of(printers, "My Shell Speed").items.opt("ensure_vertical_shell_thickness").get<EnsureVerticalShellThickness>()
          == parent);
}

TEST_CASE("A preset written by PrusaSlicer 3.0 is not imported as a 2.x preset", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const std::string preset{"inherits = " + speed_parent + "\nperimeters = 4\n"};
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {LegacyPresetSource{
             .kind   = LegacyPresetKind::Print,
             .name   = "My 3.0 Speed",
             .origin = "My 3.0 Speed.ini",
             .ini    = "# generated by PrusaSlicer 3.0.0 on 2026-12-07 at 05:53:14 UTC\n" + preset,
         },
         // A print of 2.x of an SLA printer.
         source_of(LegacyPresetKind::Print, "My SLA Speed", "printer_technology = SLA\n" + preset),
         // A print of 2.x without a printer technology is a print of an FFF printer.
         source_of(LegacyPresetKind::Print, "My Speed", preset)},
        folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& written_by_3_0 = entry_of(plan.entries, LegacyPresetKind::Print, "My 3.0 Speed");
    CHECK(written_by_3_0.outcome == Outcome::Skipped);
    CHECK(written_by_3_0.reason == "It was written by PrusaSlicer 3.0, not a preset of PrusaSlicer 2.x.");
    const auto& sla = entry_of(plan.entries, LegacyPresetKind::Print, "My SLA Speed");
    CHECK(sla.outcome == Outcome::Skipped);
    CHECK(sla.reason.starts_with("The preset cannot be imported: "));
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
    CHECK(plan.presets.size() == 1);
}

TEST_CASE(
    "A 2.x preset with an option new in PrusaSlicer 3.0 is imported with its value",
    "[legacy_preset_import]"
)
{
    // Fork-Issue #774: the generator line of PrusaSlicer 2.x decides. The option of 3.0 keeps its
    // value, as an option the preset changes. Without a generator line, the option makes it a
    // preset of PrusaSlicer 3.0, as before.
    const PresetFolders folders;
    const std::string preset{
        "inherits = " + speed_parent + "\nfirst_layer_solid_infill_speed = 25\nperimeters = 5\n"
    };
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Print, "My Solid Speed", preset),
         LegacyPresetSource{
             .kind   = LegacyPresetKind::Print,
             .name   = "My Unmarked Speed",
             .origin = "My Unmarked Speed.ini",
             .ini    = preset,
         }},
        folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& unmarked = entry_of(plan.entries, LegacyPresetKind::Print, "My Unmarked Speed");
    CHECK(unmarked.outcome == Outcome::Skipped);
    CHECK(unmarked.reason == "It was written by PrusaSlicer 3.0, not a preset of PrusaSlicer 2.x.");
    const auto& speed = entry_of(plan.entries, LegacyPresetKind::Print, "My Solid Speed");
    CHECK(speed.outcome == Outcome::Imported);
    const Slic3r::Biz::LegacyImportIssue* kept{find_issue(speed, "first_layer_solid_infill_speed")};
    REQUIRE(kept != nullptr);
    CHECK(kept->kind == Slic3r::Biz::LegacyImportIssue::Kind::Check);
    const auto& node = planned_preset(plan, "My Solid Speed").preset.variants.front();
    CHECK(node.values.contains("first_layer_solid_infill_speed"));
    CHECK(node.values.contains("perimeters"));

    REQUIRE(
        Slic3r::Biz::Preset::
            commit_legacy_preset_import(plan, folders.paths, folders.physical_printers)
                .files.size()
        == 1
    );
    const auto printers = evaluate(folders.load(), "PrusaResearch", "mk4s", "0.4");
    const auto* imported = find_print(printers, "My Solid Speed");
    REQUIRE(imported != nullptr);
    const auto& print = std::get<Slic3r::Domain::PrintSettings>(imported->preset.values);
    CHECK(
        print.items.opt("first_layer_solid_infill_speed")
            .get<Slic3r::Domain::FloatOrPercentage>()
            .float_value()
        == Catch::Approx(25.)
    );
    CHECK(print.items.opt("perimeters").get<int>() == 5);
}

TEST_CASE("A legacy value of other settings is reported with its original value", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Print,
            "My Hot Speed",
            "inherits = " + speed_parent + "\nbed_temperature = 85\nfilament_load_time = 15\nperimeters = 5\n"
        )},
        folders.load()
    )};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    // A key of the filament settings of 3.0, and one a migration moves to the printer settings.
    CHECK(report.find(
              "not imported: bed_temperature = 85. PrusaSlicer 3.0 has it in the filament settings, which a print "
              "preset does not set: it is not imported.\n"
          )
          != std::string::npos);
    CHECK(report.find("not imported: filament_load_time = 15. PrusaSlicer 3.0 has it in the printer settings") != std::string::npos);
    const auto& node = single_preset(plan).preset.variants.front();
    CHECK_FALSE(node.values.contains("bed_temperature"));
    CHECK(node.values.contains("perimeters"));
}

TEST_CASE("Legacy preset names that differ in letter case get different names", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const std::string preset{"inherits = " + speed_parent + "\nperimeters = 4\n"};
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Print, "Étage", preset), source_of(LegacyPresetKind::Print, "étage", preset)},
        folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "Étage").new_name == "Étage");
    const auto& second = entry_of(plan.entries, LegacyPresetKind::Print, "étage");
    CHECK(second.outcome == Outcome::Renamed);
    CHECK(second.new_name == "étage (2)");
    CHECK(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 2);
}

TEST_CASE("A legacy value equal to the base as 2.x expresses it is imported", "[legacy_preset_import]")
{
    using Slic3r::Domain::BrimType;
    const std::string speed_id{"2YZI/rBnTv+CYYW2XgUzsA"};
    const auto vendor_bundle = [&](const PresetFolders& folders) {
        Bundle bundle{folders.load()};
        // No brim, with a dormant width other than the 5 mm the migration gives a brim of width 0.
        set_value(bundle, speed_id, "brim_width", 10.);
        // A width in percent of the 0.4 nozzle: 0.5 mm.
        set_percent_width(bundle, speed_id, 125.);
        return bundle;
    };
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Print, "My Brim", "inherits = " + speed_parent + "\nbrim_width = 5\n"),
         source_of(LegacyPresetKind::Print, "My Brim Type", "inherits = " + speed_parent + "\nbrim_type = outer_only\n"),
         source_of(LegacyPresetKind::Print, "My Width", "inherits = " + speed_parent + "\nperimeter_extrusion_width = 0.5\n"),
         // Approximated (a unit after the number): the width is set as well as the type.
         source_of(LegacyPresetKind::Print, "My Brim Zero", "inherits = " + speed_parent + "\nbrim_width = 0mm\n")},
        vendor_bundle(folders)
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.presets.size() == 4);
    CHECK(planned_preset(plan, "My Brim Zero").preset.variants.front().values.contains("brim_width"));
    CHECK(planned_preset(plan, "My Brim").preset.variants.front().values.contains("brim_type"));
    CHECK(planned_preset(plan, "My Brim").preset.variants.front().values.contains("brim_width"));
    // A type alone does not turn the brim on (2.9: width 0): no enabled type is stored.
    const auto& type_only = planned_preset(plan, "My Brim Type").preset.variants.front();
    CHECK_FALSE(type_only.values.contains("brim_type"));
    CHECK_FALSE(type_only.values.contains("brim_width"));
    CHECK(planned_preset(plan, "My Width").preset.variants.front().values.contains("perimeter_extrusion_width"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 4);

    const auto printers = evaluate(vendor_bundle(folders), "PrusaResearch", "mk4s", "0.4");
    const auto& parent = print_of(printers, speed_parent);
    CHECK(parent.items.opt("brim_type").get<BrimType>() == BrimType::NoBrim);
    CHECK(parent.items.opt("brim_width").get<double>() == Catch::Approx(10.));
    const auto& brim = print_of(printers, "My Brim");
    CHECK(brim.items.opt("brim_type").get<BrimType>() == BrimType::OuterOnly);
    CHECK(brim.items.opt("brim_width").get<double>() == Catch::Approx(5.));
    CHECK(print_of(printers, "My Brim Type").items.opt("brim_type").get<BrimType>() == BrimType::NoBrim);
    // 2.9 width 0 is no brim with the default width, not the parent's dormant 10 mm.
    const auto& zero = print_of(printers, "My Brim Zero");
    CHECK(zero.items.opt("brim_type").get<BrimType>() == BrimType::NoBrim);
    CHECK(zero.items.opt("brim_width").get<double>() == Catch::Approx(5.));
    // The absolute width the preset sets, not the parent's percentage (0.75 mm on a 0.6 nozzle).
    const auto width = print_of(printers, "My Width").items.opt("perimeter_extrusion_width").get<Slic3r::Domain::FloatOrPercentage>();
    CHECK_FALSE(width.is_percentage());
    CHECK(width.float_value() == Catch::Approx(0.5));
}

TEST_CASE("A preset with a key of PrusaSlicer 3.0 only is not imported as a 2.x preset", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // No generator line: the key decides.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {LegacyPresetSource{
            .kind   = LegacyPresetKind::Print,
            .name   = "My 3.0 Speed",
            .origin = "My 3.0 Speed.ini",
            .ini    = "inherits = " + speed_parent + "\nfirst_layer_solid_infill_speed = 90\n",
        }},
        folders.load()
    )};
    REQUIRE(plan.entries.size() == 1);
    CHECK(plan.entries.front().outcome == Outcome::Skipped);
    CHECK(plan.entries.front().reason == "It was written by PrusaSlicer 3.0, not a preset of PrusaSlicer 2.x.");
    CHECK(plan.presets.empty());
}

TEST_CASE("A legacy value the migration moves to another option sets only that option", "[legacy_preset_import]")
{
    const std::string speed_id{"2YZI/rBnTv+CYYW2XgUzsA"};
    const auto vendor_bundle = [&](const PresetFolders& folders) {
        Bundle bundle{folders.load()};
        set_value(bundle, speed_id, "first_layer_speed", 30.);
        set_value(bundle, speed_id, "first_layer_infill_speed", 40.);
        set_value(bundle, speed_id, "first_layer_solid_infill_speed", 50.);
        return bundle;
    };
    const PresetFolders folders;
    // 2.9: first_layer_infill_speed is the speed of the solid infill of the first layer, also with
    // trailing text (read as 40, approximated).
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(LegacyPresetKind::Print, "My First Layer", "inherits = " + speed_parent + "\nfirst_layer_infill_speed = 40\n"),
         source_of(LegacyPresetKind::Print, "My First Layer mm", "inherits = " + speed_parent + "\nfirst_layer_infill_speed = 40mm\n"),
         // 2.x: a skirt as tall as the object is the draft shield.
         source_of(LegacyPresetKind::Print, "My Shield", "inherits = " + speed_parent + "\nskirt_height = -1\n")},
        vendor_bundle(folders)
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.presets.size() == 3);
    for (const std::string name : {"My First Layer", "My First Layer mm"}) {
        CAPTURE(name);
        const auto& node = planned_preset(plan, name).preset.variants.front();
        CHECK(node.values.contains("first_layer_solid_infill_speed"));
        CHECK_FALSE(node.values.contains("first_layer_infill_speed"));
    }
    const auto& shield = planned_preset(plan, "My Shield").preset.variants.front();
    CHECK(shield.values.contains("draft_shield"));
    CHECK_FALSE(shield.values.contains("skirt_height"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers).files.size() == 3);

    const auto printers = evaluate(vendor_bundle(folders), "PrusaResearch", "mk4s", "0.4");
    const auto speed = [&](const std::string& name, const std::string& key) {
        return print_of(printers, name).items.opt(key).get<Slic3r::Domain::FloatOrPercentage>().float_value();
    };
    CHECK(speed(speed_parent, "first_layer_solid_infill_speed") == Catch::Approx(50.));
    for (const std::string name : {"My First Layer", "My First Layer mm"}) {
        CAPTURE(name);
        CHECK(speed(name, "first_layer_solid_infill_speed") == Catch::Approx(40.));
        CHECK(speed(name, "first_layer_infill_speed") == Catch::Approx(40.));
        CHECK(speed(name, "first_layer_speed") == Catch::Approx(30.));
    }
    using Slic3r::Domain::DraftShield;
    CHECK(print_of(printers, speed_parent).items.opt("draft_shield").get<DraftShield>() == DraftShield::dsDisabled);
    CHECK(print_of(printers, "My Shield").items.opt("draft_shield").get<DraftShield>() == DraftShield::dsEnabled);
    CHECK(print_of(printers, "My Shield").items.opt("skirt_height").get<int>()
          == print_of(printers, speed_parent).items.opt("skirt_height").get<int>());
}

// Printers, and parents of another name in PrusaSlicer 3.0. The data directory has a part of the
// vendor profiles of PrusaSlicer 2.9.7 (vendor/PrusaResearch.ini, PrusaResearchSLA.ini,
// Creality.ini) and the installed printers (PrusaSlicer.ini).

namespace {

using Slic3r::Biz::Preset::LegacySystemPresets;
using ParentMatch = LegacyPresetImportEntry::ParentMatch;

LegacySystemPresets system_presets() { return Slic3r::Biz::Preset::read_legacy_system_presets(fixture("legacy_2_9_7_datadir")); }

LegacyPresetImportPlan plan_data_dir(const Bundle& bundle)
{
    return Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), bundle, system_presets()
    );
}

// The printer configurations of the user written by the import.
std::vector<Slic3r::Domain::Preset::HwPrinterConfig> written_printer_configs(const PresetFolders& folders)
{
    const auto loaded = IO::load_user_printer_configs(fs::path{folders.paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME);
    REQUIRE(loaded.has_value());
    return loaded->configs;
}

const Slic3r::Domain::Preset::HwPrinterConfig& config_named(
    const std::vector<Slic3r::Domain::Preset::HwPrinterConfig>& configs, const std::string& name
)
{
    const auto it = std::ranges::find_if(configs, [&](const auto& config) { return config.name == name; });
    REQUIRE(it != configs.end());
    return *it;
}

std::vector<EvaluatedPrinterPreset> evaluate_config(const Bundle& bundle, const Slic3r::Domain::Preset::HwPrinterConfig& hw_config)
{
    const auto& vendor_bundle = bundle.vendor_bundles.at(hw_config.vendor_id);
    return Slic3r::Biz::Preset::PresetEvaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info}.evaluate(hw_config);
}

const EvaluatedPrinterPreset* find_printer(const std::vector<EvaluatedPrinterPreset>& printers, const std::string& name)
{
    const auto it = std::ranges::find_if(printers, [&](const EvaluatedPrinterPreset& p) { return p.preset.name == name; });
    return it == printers.end() ? nullptr : &*it;
}

const Slic3r::Domain::Preset::EvaluatedToolPrintPreset* find_tool_print(
    const std::vector<EvaluatedPrinterPreset>& printers, const std::string& name
)
{
    for (const EvaluatedPrinterPreset& printer : printers)
        for (const auto& print : printer.prints)
            for (const auto& tool_presets : print.tools)
                for (const auto& tool : tool_presets)
                    if (tool.preset.name == name)
                        return &tool;
    return nullptr;
}

} // namespace

TEST_CASE("The vendor profiles and installed printers of a legacy data directory are read", "[legacy_preset_import]")
{
    const LegacySystemPresets system{system_presets()};
    CHECK(system.errors.empty());
    CHECK(
        system.installed_printers
        == std::vector<std::string>{
            "Creality Ender-3 (0.4 mm nozzle)",
            "Original Prusa i3 MK3S & MK3S+",
            "Original Prusa MK4S 0.4 nozzle",
            "Original Prusa SL1S SPEED",
        }
    );
    // Flattened with the presets it inherits; abstract presets are not presets.
    const auto* quality = system.find(LegacyPresetKind::Print, "0.15mm QUALITY @MK3");
    REQUIRE(quality != nullptr);
    CHECK(quality->vendor == "PrusaResearch");
    CHECK(quality->values.at("perimeters") == "2");
    CHECK(quality->values.at("compatible_printers_condition").find("PRINTER_MODEL_MK3") != std::string::npos);
    CHECK_FALSE(quality->values.contains("inherits"));
    CHECK(system.find(LegacyPresetKind::Print, "*MK3*") == nullptr);
    // The parents of the later ones win: "*PLAPG4S*" after "Prusament PLA @PGIS".
    const auto* mk4s_pla = system.find(LegacyPresetKind::Filament, "Prusament PLA @MK4S");
    REQUIRE(mk4s_pla != nullptr);
    CHECK(mk4s_pla->values.at("compatible_printers_condition").starts_with("printer_model=~/(MK4S|"));
    // A preset of an older name (renamed_from).
    const auto* ender = system.find(LegacyPresetKind::Print, "0.20mm NORMAL @ENDER3");
    REQUIRE(ender != nullptr);
    CHECK(ender->name == "0.20 mm NORMAL (0.4 mm nozzle) @CREALITY");
    CHECK(ender->vendor == "Creality");
    // A filament of a vendor profile of templates has the name PrusaSlicer 2.x gives it.
    CHECK(system.template_vendors == std::set<std::string>{"Templates"});
    const auto* ngen = system.find(LegacyPresetKind::Filament, "ColorFabb nGen @Template");
    REQUIRE(ngen != nullptr);
    CHECK(ngen->vendor == "Templates");
    CHECK(ngen->values.at("bed_temperature") == "90");
    CHECK(system.find(LegacyPresetKind::Filament, "ColorFabb nGen") == nullptr);

    // A data directory without vendor profiles has none.
    const PresetFolders folders;
    CHECK(Slic3r::Biz::Preset::read_legacy_system_presets(folders.temp).empty());
}

TEST_CASE("Legacy printers are imported as printer configurations and printer presets", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{plan_data_dir(folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));

    const auto& mk4s = entry_of(plan.entries, LegacyPresetKind::Printer, "My MK4S");
    CHECK(mk4s.outcome == Outcome::Imported);
    CHECK(mk4s.new_name == "My MK4S");
    CHECK_FALSE(mk4s.parent_name.empty());
    CHECK(mk4s.reason == "It is added as the printer configuration \"My MK4S\".");
    const auto& mk3s = entry_of(plan.entries, LegacyPresetKind::Printer, "My MK3S");
    CHECK(mk3s.outcome == Outcome::Imported);
    CHECK(
        mk3s.reason
        == "The values of its extruders that differ from the tool print presets of PrusaSlicer 3.0 are imported as "
           "the tool print preset \"My MK3S\". It is added as the printer configuration \"My MK3S\"."
    );
    CHECK(entry_of(plan.entries, LegacyPresetKind::Printer, "My SL1S").outcome == Outcome::Imported);
    REQUIRE(plan.printer_configs.size() == 3);

    // The printer configuration of the printer model and nozzle of the 2.x printer.
    const auto& mk4s_config = std::ranges::find_if(plan.printer_configs, [](const auto& c) { return c.hw_config.name == "My MK4S"; })->hw_config;
    CHECK(mk4s_config.vendor_id == "PrusaResearch");
    CHECK(mk4s_config.template_id == std::optional<std::string>{"mk4s"});
    REQUIRE(mk4s_config.tools.size() == 1);
    CHECK(std::get<double>(mk4s_config.tools.front().features.at("nozzle_diameter")) == Catch::Approx(0.4));
    CHECK_FALSE(std::get<bool>(mk4s_config.tools.front().features.at("nozzle_high_flow")));

    // The printer preset stores the values that differ from its parent, the tool print preset the
    // retraction of the extruder.
    const auto& mk3s_printer = planned_preset(plan, "My MK3S");
    CHECK(mk3s_printer.preset.kind == Slic3r::Domain::Preset::PresetKind::FdmPrinter);
    CHECK(mk3s_printer.preset.variants.front().values.contains("max_print_height"));
    const auto tool = std::ranges::find_if(plan.presets, [](const auto& p) {
        return p.name == "My MK3S" && p.preset.kind == Slic3r::Domain::Preset::PresetKind::FdmToolPrint;
    });
    REQUIRE(tool != plan.presets.end());
    CHECK(tool->preset.variants.front().values.contains("retract_length"));

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
    CHECK(entry_of(result.entries, LegacyPresetKind::Printer, "My MK3S").outcome == Outcome::Imported);
    CHECK(result.printer_configs_file == (fs::path{folders.paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME).string());
    // Nothing is selected.
    CHECK_FALSE(fs::exists(fs::path{folders.paths.user_config_path} / IO::PRESET_SELECTION_FILE_NAME));

    // As after a restart: the printer configurations of the user and the presets.
    const auto configs = written_printer_configs(folders);
    CHECK(configs.size() == 3);
    const Bundle bundle{folders.load()};
    const auto mk3s_printers = evaluate_config(bundle, config_named(configs, "My MK3S"));
    const auto* my_mk3s = find_printer(mk3s_printers, "My MK3S");
    REQUIRE(my_mk3s != nullptr);
    CHECK(my_mk3s->preset.origin == Slic3r::Domain::Preset::PresetOrigin::User);
    const auto& printer_settings = std::get<Slic3r::Domain::PrinterSettings>(my_mk3s->preset.values);
    CHECK(printer_settings.items.opt("max_print_height").get<double>() == Catch::Approx(200.));
    const auto* my_tool = find_tool_print(mk3s_printers, "My MK3S");
    REQUIRE(my_tool != nullptr);
    const auto& tool_settings = std::get<Slic3r::Domain::ToolPrintSettings>(my_tool->preset.values);
    REQUIRE(tool_settings.overrides.get("retract_length").has_value());
    CHECK(tool_settings.overrides.get("retract_length")->get<double>() == Catch::Approx(1.2));

    const auto sl1s_printers = evaluate_config(bundle, config_named(configs, "My SL1S"));
    const auto* my_sl1s = find_printer(sl1s_printers, "My SL1S");
    REQUIRE(my_sl1s != nullptr);
    CHECK(std::get<Slic3r::Domain::SLAPrinterSettings>(my_sl1s->preset.values).items.opt("max_exposure_time").get<double>()
          == Catch::Approx(100.));
    CHECK(find_printer(evaluate_config(bundle, config_named(configs, "My MK4S")), "My MK4S") != nullptr);
}

TEST_CASE("A legacy printer PrusaSlicer 3.0 cannot create is skipped with the presets for it only", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{plan_data_dir(folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& ender = entry_of(plan.entries, LegacyPresetKind::Printer, "My Ender-3");
    CHECK(ender.outcome == Outcome::Skipped);
    CHECK(ender.reason == "PrusaSlicer 3.0 cannot create this printer yet: PrusaSlicer 3.0 has no printer model \"ENDER3\".");
    const auto& print = entry_of(plan.entries, LegacyPresetKind::Print, "My Ender Print");
    CHECK(print.outcome == Outcome::Skipped);
    // Its condition admits only printers PrusaSlicer 3.0 cannot create; a condition is no list of the
    // printers it depends on, so it is skipped for want of a parent on the printers it admits.
    CHECK(
        print.reason
        == "Its parent preset \"0.20mm NORMAL @ENDER3\" has no counterpart in PrusaSlicer 3.0, and of the printers of this "
           "import it applies only to printers that PrusaSlicer 3.0 cannot create yet: \"My Ender-3\", \"Creality Ender-3 (0.4 mm "
           "nozzle)\"."
    );
    CHECK(std::ranges::none_of(plan.printer_configs, [](const auto& c) { return c.hw_config.name == "My Ender-3"; }));

    // Its own list of printers decides, not the condition of its parent (which admits the MK3S of
    // 0.4 mm): it applies only to the printer of the 0.9 mm nozzle, which PrusaSlicer 3.0 cannot create.
    const auto& mk3s_09 = entry_of(plan.entries, LegacyPresetKind::Printer, "My MK3S 0.9");
    CHECK(mk3s_09.outcome == Outcome::Skipped);
    CHECK(
        mk3s_09.reason
        == "PrusaSlicer 3.0 cannot create this printer yet: PrusaSlicer 3.0 has no nozzle 0.9 mm for the printer "
           "model \"MK3S\"."
    );
    const auto& fine = entry_of(plan.entries, LegacyPresetKind::Print, "My Fine Quality");
    CHECK(fine.outcome == Outcome::Skipped);
    CHECK(
        fine.reason
        == "In PrusaSlicer 2.x it applies only to printers that PrusaSlicer 3.0 cannot create yet: \"My MK3S 0.9\"."
    );
    CHECK(std::ranges::none_of(plan.presets, [&](const auto& p) { return plan.entries.at(p.entry).name == "My Fine Quality"; }));
}

TEST_CASE("A legacy preset of a parent of the same name for printers PrusaSlicer 3.0 cannot create is skipped", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A print saved from "0.20mm SPEED @MK4S 0.4" (which PrusaSlicer 3.0 has) for the 0.9 mm printer only.
    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    sources.push_back(source_of(
        LegacyPresetKind::Print, "My 0.9 Speed",
        "compatible_printers = \"My MK3S 0.9\"\n"
        "compatible_printers_condition = printer_notes=~/.*PRINTER_MODEL_MK4S.*/ and nozzle_diameter[0]==0.4\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 5\n"
    ));
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    const auto& speed = entry_of(plan.entries, LegacyPresetKind::Print, "My 0.9 Speed");
    CHECK(speed.outcome == Outcome::Skipped);
    CHECK(
        speed.reason
        == "In PrusaSlicer 2.x it applies only to printers that PrusaSlicer 3.0 cannot create yet: \"My MK3S 0.9\"."
    );
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
}

TEST_CASE("A legacy preset whose condition admits only a printer PrusaSlicer 3.0 cannot create of a config bundle is imported", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A config bundle has the user printers only: a custom printer of 0.4 mm without a vendor model, not
    // the installed MK4S. The condition of the print admits both, its list names none of them.
    const fs::path bundle_file{folders.temp / "PrusaSlicer_config_bundle.ini"};
    write_file(
        bundle_file,
        "# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"
        "\n"
        "[print:My Nozzle Speed]\n"
        "compatible_printers =\n"
        "compatible_printers_condition = nozzle_diameter[0] == 0.4\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 5\n"
        "\n"
        "[printer:My Custom Printer]\n"
        "bed_shape = 0x0,200x0,200x200,0x200\n"
        "inherits =\n"
        "nozzle_diameter = 0.4\n"
        "printer_model =\n"
        "printer_notes =\n"
        "printer_technology = FFF\n"
        "printer_variant =\n"
        "printer_vendor =\n"
        "retract_length = 2\n"
        "\n"
        "[presets]\n"
        "filament =\n"
        "print = My Nozzle Speed\n"
        "printer = My Custom Printer\n"
        "sla_material =\n"
        "sla_print =\n"
    );
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_config_bundle(bundle_file), folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(entry_of(plan.entries, LegacyPresetKind::Printer, "My Custom Printer").outcome == Outcome::Skipped);
    const auto& speed = entry_of(plan.entries, LegacyPresetKind::Print, "My Nozzle Speed");
    CHECK(speed.outcome == Outcome::Imported);
    CHECK(speed.parent_match == ParentMatch::SameName);
    CHECK(speed.parent_name == "0.20mm SPEED @MK4S 0.4");
    CHECK(std::ranges::any_of(plan.presets, [&](const auto& p) { return plan.entries.at(p.entry).name == "My Nozzle Speed"; }));
}

TEST_CASE("A legacy printer with a nozzle PrusaSlicer 3.0 has no tool for is skipped", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A printer detached from "Original Prusa i3 MK3S & MK3S+ MMU3 Single 0.8 nozzle" (an excerpt of its
    // keys): PrusaSlicer 3.0 has no 0.8 mm nozzle for the MMU3 in single mode.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Printer, "My MMU3 0.8",
            "inherits = \n"
            "nozzle_diameter = 0.8\n"
            "nozzle_high_flow = 0\n"
            "printer_model = MK3SMMU3\n"
            "printer_notes = Don't remove the following keywords! These keywords are used in the \"compatible printer\" "
            "condition of the print and filament profiles to link the particular print and filament profiles to this "
            "printer profile.\\nPRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_MK3\\nPRINTER_HAS_MMU\\nMMU3\\n\n"
            "printer_technology = FFF\n"
            "printer_variant = 0.8\n"
        )},
        folders.load(), system_presets()
    )};
    REQUIRE(plan.entries.size() == 1);
    CHECK(plan.entries[0].outcome == Outcome::Skipped);
    CHECK(
        plan.entries[0].reason
        == "PrusaSlicer 3.0 cannot create this printer yet: PrusaSlicer 3.0 has no nozzle 0.8 mm for the printer model "
           "\"MK3SMMU3\"."
    );
    CHECK(plan.printer_configs.empty());
    CHECK(plan.presets.empty());
}

TEST_CASE("A legacy parent of another name in PrusaSlicer 3.0 is found for the imported printers", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{plan_data_dir(folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));

    // On the imported MK3S, which the 2.9 parent applies to.
    const auto& quality = entry_of(plan.entries, LegacyPresetKind::Print, "My Quality");
    CHECK(quality.outcome == Outcome::Imported);
    CHECK(quality.parent_match == ParentMatch::ShortName);
    CHECK(quality.parent_name == "0.15mm QUALITY @MK3 0.4");
    CHECK(
        quality.reason
        == "Its parent \"0.15mm QUALITY @MK3\" is \"0.15mm QUALITY @MK3 0.4\" in PrusaSlicer 3.0, for the printer \"My MK3S\"."
    );
    // "Prusament PLA" of 2.9 does not apply to the MK4S (a "PG" printer), it does to the MK3S.
    const auto& prusament = entry_of(plan.entries, LegacyPresetKind::Filament, "My Prusament");
    CHECK(prusament.outcome == Outcome::Imported);
    CHECK(prusament.parent_match == ParentMatch::ShortName);
    CHECK(prusament.reason.find("for the printer \"My MK3S\"") != std::string::npos);
    const auto& mk4s_pla = entry_of(plan.entries, LegacyPresetKind::Filament, "My MK4S PLA");
    CHECK(mk4s_pla.outcome == Outcome::Imported);
    CHECK(mk4s_pla.parent_match == ParentMatch::ShortName);
    CHECK(mk4s_pla.parent_name == "Prusament PLA @MK4S 0.4");
    CHECK(mk4s_pla.reason.find("for the printer \"My MK4S\"") != std::string::npos);
    // The material of the layer height of the 2.9 name, of the SL1S.
    const auto& orange = entry_of(plan.entries, LegacyPresetKind::SlaMaterial, "My Orange");
    CHECK(orange.outcome == Outcome::Imported);
    CHECK(orange.parent_match == ParentMatch::ShortName);
    CHECK(orange.parent_name == "Prusament Resin Model Prusa Orange @SL1S 0.05");
    CHECK(orange.reason.find("for the printer \"My SL1S\"") != std::string::npos);
    // A parent PrusaSlicer 3.0 has no preset like: the default filament of the printer (default_material
    // of its default print preset, "0.15mm QUALITY" of default_print), not the first one it offers.
    const auto& edge = entry_of(plan.entries, LegacyPresetKind::Filament, "My Edge");
    CHECK(edge.outcome == Outcome::Imported);
    CHECK(edge.parent_match == ParentMatch::PrinterDefault);
    CHECK(edge.parent_name == "Prusament PLA @MK2.5_MK3 0.4");
    CHECK(
        edge.reason
        == "PrusaSlicer 3.0 has no preset like its parent \"E3D Edge\" for the printer \"My MK3S\": it is based on \""
            "Prusament PLA @MK2.5_MK3 0.4\", the default filament preset of the printer. It applied to the printers \"My MK3S 0.9\" too, "
            "which PrusaSlicer 3.0 cannot create yet. The values it does not set are those of \"E3D Edge\" in "
            "PrusaSlicer 2.x."
    );
    // A filament saved from a template filament of 2.x, named "<name> @Template" there.
    const auto& ngen = entry_of(plan.entries, LegacyPresetKind::Filament, "My nGen");
    CHECK(ngen.outcome == Outcome::Imported);
    CHECK(ngen.parent_match == ParentMatch::ShortName);
    CHECK(ngen.parent_name.starts_with("colorFabb nGen"));
    CHECK(ngen.reason.starts_with("Its parent \"ColorFabb nGen @Template\" is \"colorFabb nGen"));
    CHECK(ngen.reason.find("for the printer \"My MK3S\"") != std::string::npos);
    // The presets of the same name in 3.0 are found as before.
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").parent_match == ParentMatch::SameName);

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    const auto configs = written_printer_configs(folders);
    const Bundle bundle{folders.load()};
    const auto mk3s = evaluate_config(bundle, config_named(configs, "My MK3S"));
    const auto* my_quality = find_print(mk3s, "My Quality");
    REQUIRE(my_quality != nullptr);
    CHECK(std::get<Slic3r::Domain::PrintSettings>(my_quality->preset.values).items.opt("perimeters").get<int>() == 3);
    const auto* my_edge = find_material(mk3s, "My Edge");
    REQUIRE(my_edge != nullptr);
    const auto& edge_values = std::get<Slic3r::Domain::FilamentSettings>(my_edge->preset.values);
    CHECK(edge_values.items.opt("temperature").get<int>() == 245);
    // A value it does not set is that of its 2.x parent (as PrusaSlicer 2.x has it), not of the 3.0
    // parent (Prusament PLA, 60 °C).
    const LegacySystemPresets system{system_presets()};
    const auto* e3d_edge = system.find(LegacyPresetKind::Filament, "E3D Edge");
    REQUIRE(e3d_edge != nullptr);
    CHECK(edge_values.items.opt("bed_temperature").get<int>() == std::stoi(e3d_edge->values.at("bed_temperature")));
    CHECK(edge_values.items.opt("bed_temperature").get<int>() != 60);
    CHECK(edge_values.items.opt("first_layer_temperature").get<int>() == std::stoi(e3d_edge->values.at("first_layer_temperature")));
    // Its parent is the default filament, not the first one offered.
    const auto* default_print = find_print(mk3s, "0.15mm QUALITY @MK3 0.4");
    REQUIRE(default_print != nullptr);
    REQUIRE_FALSE(default_print->materials.empty());
    const auto first_material = std::ranges::find_if(default_print->materials.front(), [](const auto& m) {
        return m.preset.origin == Slic3r::Domain::Preset::PresetOrigin::System;
    });
    REQUIRE(first_material != default_print->materials.front().end());
    CHECK(first_material->preset.name != "Prusament PLA @MK2.5_MK3 0.4");
    const auto* default_material = find_material(mk3s, "Prusament PLA @MK2.5_MK3 0.4");
    REQUIRE(default_material != nullptr);
    CHECK(planned_preset(plan, "My Edge").preset.variants.front().unconditional_inherits
          == std::vector<std::string>{default_material->preset.id});
    const auto* my_ngen = find_material(mk3s, "My nGen");
    REQUIRE(my_ngen != nullptr);
    CHECK(std::get<Slic3r::Domain::FilamentSettings>(my_ngen->preset.values).items.opt("first_layer_temperature").get<int>() == 235);

    // A parent of the name without the suffix is the 2.x parent renamed: it gives the values the
    // preset does not set (as a parent of the same name), not the values of the 2.x parent. "My
    // Quality" sets the perimeters only; its 2.x parent has another brim width (0 mm) than "0.15mm
    // QUALITY @MK3 0.4".
    const auto* quality_04 = find_print(mk3s, "0.15mm QUALITY @MK3 0.4");
    REQUIRE(quality_04 != nullptr);
    const auto& quality_parent = std::get<Slic3r::Domain::PrintSettings>(quality_04->preset.values);
    const auto& quality_values = std::get<Slic3r::Domain::PrintSettings>(my_quality->preset.values);
    const auto* legacy_quality = system.find(LegacyPresetKind::Print, "0.15mm QUALITY @MK3");
    REQUIRE(legacy_quality != nullptr);
    const double parent_brim{quality_parent.items.opt("brim_width").get<double>()};
    REQUIRE(parent_brim != Catch::Approx(std::stod(legacy_quality->values.at("brim_width"))));
    CHECK(quality_values.items.opt("brim_width").get<double>() == Catch::Approx(parent_brim));
    // Nothing but the perimeters is stored.
    for (const auto& [key, value] : planned_preset(plan, "My Quality").preset.variants.front().values) {
        CAPTURE(key);
        CHECK(key == "perimeters");
    }
    CHECK(find_material(mk3s, "My Prusament") != nullptr);
    CHECK(find_material(evaluate_config(bundle, config_named(configs, "My MK4S")), "My MK4S PLA") != nullptr);
    const auto sl1s = evaluate_config(bundle, config_named(configs, "My SL1S"));
    const auto* my_orange = find_material(sl1s, "My Orange");
    REQUIRE(my_orange != nullptr);
    CHECK(std::get<Slic3r::Domain::SLAMaterialSettings>(my_orange->preset.values).items.opt("exposure_time").get<double>()
          == Catch::Approx(2.6));
}

TEST_CASE("Without legacy vendor profiles a renamed parent is found on the imported printers", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_config_bundle(fixture("legacy_2_9_7_bundle.ini")), folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& mk4s_pla = entry_of(plan.entries, LegacyPresetKind::Filament, "My MK4S PLA");
    CHECK(mk4s_pla.outcome == Outcome::Imported);
    CHECK(mk4s_pla.parent_match == ParentMatch::ShortName);
    CHECK(mk4s_pla.parent_name == "Prusament PLA @MK4S 0.4");
    CHECK(
        mk4s_pla.reason
        == "Its parent \"Prusament PLA @MK4S\" is \"Prusament PLA @MK4S 0.4\" in PrusaSlicer 3.0, for the printer "
           "\"My MK4S\". Without the vendor profiles of PrusaSlicer 2.x (as in a config bundle), it is imported for the "
           "first printer of the import that offers a preset of its name without the printer suffix."
    );
    // Its own compatibility admits no printer of the bundle.
    const auto& ender = entry_of(plan.entries, LegacyPresetKind::Print, "My Ender Print");
    CHECK(ender.outcome == Outcome::Skipped);
    CHECK(
        ender.reason
        == "Its parent preset \"0.20mm NORMAL @ENDER3\" has no counterpart in PrusaSlicer 3.0, and it applies to none "
           "of the printers of the import."
    );
    CHECK(entry_of(plan.entries, LegacyPresetKind::Printer, "My MK4S").outcome == Outcome::Imported);
}

namespace {

// A source of a printer file of the data directory under another name, with values replaced.
LegacyPresetSource printer_like(
    const std::string& file, const std::string& name, const std::vector<std::pair<std::string, std::string>>& replaced
)
{
    std::string ini{read_file(fixture("legacy_2_9_7_datadir/printer/" + file))};
    for (const auto& [from, to] : replaced) {
        const std::size_t at{ini.find(from)};
        REQUIRE(at != std::string::npos);
        ini.replace(at, from.size(), to);
    }
    return LegacyPresetSource{.kind = LegacyPresetKind::Printer, .name = name, .origin = name + ".ini", .ini = ini};
}

} // namespace

TEST_CASE("The presets for a printer configuration that cannot be saved are not saved", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A second printer of the same hardware as "My MK3S" (one printer configuration for both), and a
    // print for it only.
    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    sources.push_back(printer_like("My MK3S.ini", "My MK3S Copy", {{"retract_length = 1.2", "retract_length = 1.4"}}));
    sources.push_back(source_of(
        LegacyPresetKind::Print, "My Copy Quality",
        "compatible_printers = \"My MK3S Copy\"\n"
        "compatible_printers_condition = printer_notes=~/.*PRINTER_MODEL_MK3.*/ and nozzle_diameter[0]==0.4\n"
        "inherits = 0.15mm QUALITY @MK3\n"
        "perimeters = 5\n"
    ));
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& copy = entry_of(plan.entries, LegacyPresetKind::Printer, "My MK3S Copy");
    REQUIRE(copy.outcome == Outcome::Imported);
    CHECK(copy.reason.find("Its printer configuration is \"My MK3S\" of the printer \"My MK3S\".") != std::string::npos);
    const auto mk3s_row = std::ranges::find_if(plan.printer_configs, [](const auto& c) { return c.hw_config.name == "My MK3S"; });
    REQUIRE(mk3s_row != plan.printer_configs.end());
    const std::size_t row{static_cast<std::size_t>(mk3s_row - plan.printer_configs.begin())};
    // The presets of both printers, and the print found for the second one, are for that configuration.
    for (const auto& preset : plan.presets) {
        const std::string& name{plan.entries.at(preset.entry).name};
        CAPTURE(name);
        if (name == "My MK3S" || name == "My MK3S Copy" || name == "My Copy Quality" || name == "My Quality")
            CHECK(preset.printer_config == std::optional<std::size_t>{row});
        if (name == "My Speed" || name == "My PLA")
            CHECK_FALSE(preset.printer_config.has_value());
    }
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Copy Quality").reason.find("for the printer \"My MK3S Copy\"")
          != std::string::npos);

    // The printer configurations of a newer version of PrusaSlicer cannot be updated.
    const fs::path configs_file{fs::path{folders.paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME};
    const std::string newer{"{\"version\": 1000, \"printer_configs\": []}"};
    write_file(configs_file, newer);
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
    CHECK(read_file(configs_file) == newer);
    CHECK(result.printer_configs_file.empty());
    for (const std::string name : {"My MK3S", "My MK3S Copy"}) {
        CAPTURE(name);
        const auto& entry = entry_of(result.entries, LegacyPresetKind::Printer, name);
        CHECK(entry.outcome == Outcome::Failed);
        CHECK(entry.reason.find("cannot be saved: the file " + configs_file.string() + " was written by a newer version")
              != std::string::npos);
    }
    const auto& copy_quality = entry_of(result.entries, LegacyPresetKind::Print, "My Copy Quality");
    CHECK(copy_quality.outcome == Outcome::Failed);
    CHECK(copy_quality.reason.starts_with("The printer configuration \"My MK3S\" it is imported for cannot be saved: "));
    // No preset for the configuration is written, the others are.
    for (const auto& preset : plan.presets) {
        const fs::path path{IO::preset_path(folders.paths, preset.preset.kind, preset.name, preset.vendor_id, preset.repo_id)};
        CAPTURE(path.string());
        CHECK(fs::exists(path) == !preset.printer_config.has_value());
    }
    CHECK(fs::exists(folders.user_preset("PrusaResearch", "prusa-research-fff", "print-My Speed.yaml")));
    CHECK(entry_of(result.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);
}

TEST_CASE("Different values of the extruders of a legacy MMU printer are reported as approximated", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A printer detached from "Original Prusa MK4S MMU3 0.4 nozzle" (an excerpt of its keys): five
    // extruders (one per filament) of one physical tool, a longer retraction for the last filament.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Printer, "My MK4S MMU3",
            "inherits =\n"
            "nozzle_diameter = 0.4,0.4,0.4,0.4,0.4\n"
            "nozzle_high_flow = 0,0,0,0,0\n"
            "printer_model = MK4SMMU3\n"
            "printer_notes = Don't remove the following keywords! These keywords are used in the \"compatible printer\" "
            "condition of the print and filament profiles to link the particular print and filament profiles to this "
            "printer profile.\\nPRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_MK4S\\nPG\\nMMU3\\n\n"
            "printer_technology = FFF\n"
            "printer_variant = 0.4\n"
            "retract_length = 1,1,1,1,2\n"
            "retract_speed = 35,35,35,35,35\n"
            "single_extruder_multi_material = 1\n"
        )},
        folders.load(), system_presets()
    )};
    REQUIRE(plan.entries.size() == 1);
    const LegacyPresetImportEntry& entry{plan.entries.front()};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(entry.outcome == Outcome::Imported);
    const Slic3r::Biz::LegacyImportIssue* retract{find_issue(entry, "retract_length")};
    REQUIRE(retract != nullptr);
    CHECK(retract->kind == Slic3r::Biz::LegacyImportIssue::Kind::Approximated);
    CHECK(retract->original_value == "1,1,1,1,2");
    CHECK(retract->new_key == "retract_length");
    CHECK(retract->new_value == "2");
    CHECK(
        retract->reason
        == "PrusaSlicer 2.x has a value for each of its 5 extruders, PrusaSlicer 3.0 one for each tool of the printer "
           "(1): the value of the last extruder is used."
    );
    CHECK(std::ranges::find(entry.values.imported_keys, "retract_length") == entry.values.imported_keys.end());
    // The same value for all extruders is imported as it is.
    CHECK(find_issue(entry, "retract_speed") == nullptr);
    CHECK(std::ranges::find(entry.values.imported_keys, "retract_speed") != entry.values.imported_keys.end());
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    CHECK(report.find("retract_length = 1,1,1,1,2") != std::string::npos);
    // The tool print preset has the value reported.
    const auto tool = std::ranges::find_if(plan.presets, [](const auto& p) {
        return p.preset.kind == Slic3r::Domain::Preset::PresetKind::FdmToolPrint;
    });
    REQUIRE(tool != plan.presets.end());
    CHECK(std::get<double>(tool->preset.variants.front().values.at("retract_length")) == Catch::Approx(2.));
}

TEST_CASE("A legacy MMU printer inheriting its extruders reports the value it uses", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A user printer of the system MK4S MMU3 that sets the retraction of the five extruders, not their
    // nozzles (an edited INI): the five extruders are those of its parent.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Printer, "My MK4S MMU3",
            "inherits = Original Prusa MK4S MMU3 0.4 nozzle\n"
            "printer_model = MK4SMMU3\n"
            "printer_technology = FFF\n"
            "printer_variant = 0.4\n"
            "retract_length = 1,1,1,1,2\n"
            "single_extruder_multi_material = 1\n"
        )},
        folders.load(), system_presets()
    )};
    REQUIRE(plan.entries.size() == 1);
    const LegacyPresetImportEntry& entry{plan.entries.front()};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(entry.outcome == Outcome::Imported);
    const Slic3r::Biz::LegacyImportIssue* retract{find_issue(entry, "retract_length")};
    REQUIRE(retract != nullptr);
    CHECK(retract->kind == Slic3r::Biz::LegacyImportIssue::Kind::Approximated);
    CHECK(retract->original_value == "1,1,1,1,2");
    CHECK(retract->new_value == "2");
    CHECK(
        retract->reason
        == "PrusaSlicer 2.x has a value for each of its 5 extruders, PrusaSlicer 3.0 one for each tool of the printer "
           "(1): the value of the last extruder is used."
    );
    CHECK(std::ranges::find(entry.values.imported_keys, "retract_length") == entry.values.imported_keys.end());

    Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    const auto configs = written_printer_configs(folders);
    const Bundle bundle{folders.load()};
    const auto printers = evaluate_config(bundle, config_named(configs, "My MK4S MMU3"));
    const auto* tool = find_tool_print(printers, "My MK4S MMU3");
    REQUIRE(tool != nullptr);
    const auto& tool_settings = std::get<Slic3r::Domain::ToolPrintSettings>(tool->preset.values);
    const auto overridden = tool_settings.overrides.get("retract_length");
    const double used{overridden.has_value() ? overridden->get<double>() : tool_settings.items.opt("retract_length").get<double>()};
    CHECK(used == Catch::Approx(2.));
}

TEST_CASE("A legacy MMU printer with fewer values than extruders reports the value it uses", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // As above, with the retraction of two extruders only (an edited INI): PrusaSlicer 2.x uses the
    // first value for the extruders 3 to 5, the last extruder has a retraction of 1 mm.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Printer, "My MK4S MMU3",
            "inherits =\n"
            "nozzle_diameter = 0.4,0.4,0.4,0.4,0.4\n"
            "nozzle_high_flow = 0,0,0,0,0\n"
            "printer_model = MK4SMMU3\n"
            "printer_notes = Don't remove the following keywords! These keywords are used in the \"compatible printer\" "
            "condition of the print and filament profiles to link the particular print and filament profiles to this "
            "printer profile.\\nPRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_MK4S\\nPG\\nMMU3\\n\n"
            "printer_technology = FFF\n"
            "printer_variant = 0.4\n"
            "retract_length = 1,2\n"
            "single_extruder_multi_material = 1\n"
        )},
        folders.load(), system_presets()
    )};
    REQUIRE(plan.entries.size() == 1);
    const LegacyPresetImportEntry& entry{plan.entries.front()};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(entry.outcome == Outcome::Imported);
    const Slic3r::Biz::LegacyImportIssue* retract{find_issue(entry, "retract_length")};
    REQUIRE(retract != nullptr);
    CHECK(retract->kind == Slic3r::Biz::LegacyImportIssue::Kind::Approximated);
    CHECK(retract->original_value == "1,2");
    CHECK(retract->new_value == "1");
    CHECK(
        retract->reason
        == "PrusaSlicer 2.x has a value for each of its 5 extruders, PrusaSlicer 3.0 one for each tool of the printer "
           "(1): the value of the last extruder is used."
    );

    // The tool print preset has the value reported, after a restart too.
    Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    const auto configs = written_printer_configs(folders);
    const Bundle bundle{folders.load()};
    const auto printers = evaluate_config(bundle, config_named(configs, "My MK4S MMU3"));
    const auto* tool = find_tool_print(printers, "My MK4S MMU3");
    REQUIRE(tool != nullptr);
    const auto& tool_settings = std::get<Slic3r::Domain::ToolPrintSettings>(tool->preset.values);
    const auto overridden = tool_settings.overrides.get("retract_length");
    const double used{overridden.has_value() ? overridden->get<double>() : tool_settings.items.opt("retract_length").get<double>()};
    CHECK(used == Catch::Approx(1.));
}

TEST_CASE("The high flow nozzles of a legacy printer are read as a 2.x configuration is loaded", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // Fewer high flow values than extruders: the others have the first one (as get_at() reads them).
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {source_of(
            LegacyPresetKind::Printer, "My XL",
            "inherits =\n"
            "nozzle_diameter = 0.4,0.4,0.4,0.4,0.4\n"
            "nozzle_high_flow = 0,1\n"
            "printer_model = XL5IS\n"
            "printer_notes = Do not remove the keywords below.\\nPRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_XL\\nPG\\n\n"
            "printer_technology = FFF\n"
            "printer_variant = 0.4\n"
        )},
        folders.load(), system_presets()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    REQUIRE(plan.printer_configs.size() == 1);
    const auto& tools = plan.printer_configs.front().hw_config.tools;
    REQUIRE(tools.size() == 5);
    std::vector<bool> high_flow;
    for (const auto& tool : tools)
        high_flow.push_back(std::get<bool>(tool.features.at("nozzle_high_flow")));
    CHECK(high_flow == std::vector<bool>{false, true, false, false, false});
}

TEST_CASE("A compatibility condition of a legacy preset sees the points of the bed", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A config bundle: the MK3S with its bed of four points, two prints of a parent of another name in
    // PrusaSlicer 3.0 for a bed of three and of four points.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {
            printer_like("My MK3S.ini", "My MK3S", {{"max_print_height = 200", "bed_shape = 0x-4,250x-4,250x210,0x210\nmax_print_height = 200"}}),
            source_of(
                LegacyPresetKind::Print, "My Triangle Quality",
                "compatible_printers =\ncompatible_printers_condition = size(bed_shape) == 3\n"
                "inherits = 0.15mm QUALITY @MK3\nperimeters = 3\n"
            ),
            source_of(
                LegacyPresetKind::Print, "My Square Quality",
                "compatible_printers =\ncompatible_printers_condition = size(bed_shape) == 4\n"
                "inherits = 0.15mm QUALITY @MK3\nperimeters = 3\n"
            ),
        },
        folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& triangle = entry_of(plan.entries, LegacyPresetKind::Print, "My Triangle Quality");
    CHECK(triangle.outcome == Outcome::Skipped);
    CHECK(
        triangle.reason
        == "Its parent preset \"0.15mm QUALITY @MK3\" has no counterpart in PrusaSlicer 3.0, and it applies to none of "
           "the printers of the import."
    );
    const auto& square = entry_of(plan.entries, LegacyPresetKind::Print, "My Square Quality");
    CHECK(square.outcome == Outcome::Imported);
    CHECK(square.reason.find("cannot be evaluated") == std::string::npos);
}

TEST_CASE("A legacy preset listing a printer of the name of a system printer is imported", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A stale user printer file of the name of the installed system MK3S (left by a profile update),
    // which PrusaSlicer 3.0 cannot create (0.9 mm). PrusaSlicer 2.9 loads the system printer and
    // ignores the file: the print listing the name applies to the system printer, which PrusaSlicer 3.0
    // can create.
    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    sources.push_back(printer_like("My MK3S 0.9.ini", "Original Prusa i3 MK3S & MK3S+", {}));
    const auto quality = std::ranges::find_if(sources, [](const LegacyPresetSource& s) {
        return s.kind == LegacyPresetKind::Print && s.name == "My Quality";
    });
    REQUIRE(quality != sources.end());
    const std::size_t at{quality->ini.find("compatible_printers =\n")};
    REQUIRE(at != std::string::npos);
    quality->ini.replace(at, std::string{"compatible_printers =\n"}.size(), "compatible_printers = \"Original Prusa i3 MK3S & MK3S+\"\n");
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& entry = entry_of(plan.entries, LegacyPresetKind::Print, "My Quality");
    CHECK(entry.outcome == Outcome::Imported);
    CHECK(entry.parent_match == ParentMatch::ShortName);
    CHECK(entry.parent_name == "0.15mm QUALITY @MK3 0.4");
    // For the system printer; the user printer of its name is no printer it applied to.
    CHECK(entry.reason
          == "Its parent \"0.15mm QUALITY @MK3\" is \"0.15mm QUALITY @MK3 0.4\" in PrusaSlicer 3.0, for the printer "
             "\"Original Prusa i3 MK3S & MK3S+\".");
    // The user printer is ignored, as in PrusaSlicer 2.x.
    const auto& stale = entry_of(plan.entries, LegacyPresetKind::Printer, "Original Prusa i3 MK3S & MK3S+");
    CHECK(stale.outcome == Outcome::Skipped);
    CHECK(stale.reason == "A system printer of PrusaSlicer 2.x has the same name; PrusaSlicer 2.x uses the system printer.");
}

TEST_CASE("A legacy preset listing a system printer PrusaSlicer 3.0 cannot create is skipped despite a user printer of its name", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // The installed system MK3S MMU3 of 0.8 mm (flattened here from the MK3S: PrusaSlicer 3.0 has no
    // nozzle 0.8 mm for the MK3S MMU3), and a stale user printer file of its name with the supported
    // 0.4 mm MK3S. PrusaSlicer 2.9 ignores the file: the print listing the name applies to the system
    // printer only.
    const std::string mmu3_08{"Original Prusa i3 MK3S & MK3S+ MMU3 Single 0.8 nozzle"};
    LegacySystemPresets system{system_presets()};
    auto mmu3 = *system.find(LegacyPresetKind::Printer, "Original Prusa i3 MK3S & MK3S+");
    mmu3.name = mmu3_08;
    mmu3.values["nozzle_diameter"] = "0.8";
    mmu3.values["printer_model"] = "MK3SMMU3";
    mmu3.values["printer_variant"] = "0.8";
    mmu3.values["single_extruder_multi_material"] = "1";
    system.presets[{LegacyPresetKind::Printer, mmu3_08}] = mmu3;
    system.installed_printers.push_back(mmu3_08);

    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    sources.push_back(printer_like("My MK3S.ini", mmu3_08, {}));
    const auto quality = std::ranges::find_if(sources, [](const LegacyPresetSource& s) {
        return s.kind == LegacyPresetKind::Print && s.name == "My Quality";
    });
    REQUIRE(quality != sources.end());
    const std::size_t at{quality->ini.find("compatible_printers =\n")};
    REQUIRE(at != std::string::npos);
    quality->ini.replace(at, std::string{"compatible_printers =\n"}.size(), "compatible_printers = \"" + mmu3_08 + "\"\n");
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system)};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& stale = entry_of(plan.entries, LegacyPresetKind::Printer, mmu3_08);
    CHECK(stale.outcome == Outcome::Skipped);
    CHECK(stale.reason == "A system printer of PrusaSlicer 2.x has the same name; PrusaSlicer 2.x uses the system printer.");
    CHECK(std::ranges::none_of(plan.printer_configs, [&](const auto& c) { return c.hw_config.name == mmu3_08; }));
    const auto& entry = entry_of(plan.entries, LegacyPresetKind::Print, "My Quality");
    CHECK(entry.outcome == Outcome::Skipped);
    CHECK(entry.reason == "In PrusaSlicer 2.x it applies only to printers that PrusaSlicer 3.0 cannot create yet: \"" + mmu3_08 + "\".");
}

TEST_CASE("A legacy preset of the name of a system preset is not imported", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A user print file of the name of a system print, which PrusaSlicer 2.9 does not load.
    auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    sources.push_back(source_of(
        LegacyPresetKind::Print, "0.15mm QUALITY @MK3",
        "compatible_printers =\ncompatible_printers_condition =\ninherits = 0.15mm QUALITY @MK3\nperimeters = 5\n"
    ));
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& entry = entry_of(plan.entries, LegacyPresetKind::Print, "0.15mm QUALITY @MK3");
    CHECK(entry.outcome == Outcome::Skipped);
    CHECK(entry.reason == "A system print preset of PrusaSlicer 2.x has the same name; PrusaSlicer 2.x uses the system preset.");
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Quality").outcome == Outcome::Imported);
}

TEST_CASE("Without legacy vendor profiles a renamed parent skip names only the printers of the import", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A user-only export: the print lists the 0.9 mm user printer and the installed system MK3S, which
    // a config bundle does not have.
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {
            printer_like("My MK3S 0.9.ini", "My MK3S 0.9", {}),
            source_of(
                LegacyPresetKind::Print, "My Quality",
                "compatible_printers = \"My MK3S 0.9\";\"Original Prusa i3 MK3S & MK3S+\"\n"
                "compatible_printers_condition =\ninherits = 0.15mm QUALITY @MK3\nperimeters = 3\n"
            ),
        },
        folders.load()
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& entry = entry_of(plan.entries, LegacyPresetKind::Print, "My Quality");
    CHECK(entry.outcome == Outcome::Skipped);
    // Not the skip for printers PrusaSlicer 3.0 cannot create: the list names a printer the import
    // does not have.
    CHECK(
        entry.reason
        == "Its parent preset \"0.15mm QUALITY @MK3\" has no counterpart in PrusaSlicer 3.0, and of the printers of this "
           "import it applies only to printers that PrusaSlicer 3.0 cannot create yet: \"My MK3S 0.9\"."
    );
}

TEST_CASE("The parent of another name is found for the first printer a legacy preset applies to", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // A print of a parent of the 0.4 mm nozzle whose own condition admits the MK3S of any nozzle: on
    // the first printer, of 0.6 mm, PrusaSlicer 3.0 has no "0.15mm QUALITY": its default print is the
    // parent, although the next printer has a print of the name. Its 2.x parent has another default
    // acceleration than that parent.
    LegacySystemPresets system{system_presets()};
    system.presets.at({LegacyPresetKind::Print, "0.15mm QUALITY @MK3"}).values["default_acceleration"] = "700";
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {
            printer_like("My MK3S.ini", "My MK3S 0.6", {{"nozzle_diameter = 0.4", "nozzle_diameter = 0.6"}, {"printer_variant = 0.4", "printer_variant = 0.6"}}),
            printer_like("My MK3S.ini", "My MK3S", {}),
            source_of(
                LegacyPresetKind::Print, "My Wide Quality",
                "compatible_printers =\ncompatible_printers_condition = printer_notes=~/.*PRINTER_MODEL_MK3.*/\n"
                "inherits = 0.15mm QUALITY @MK3\nperimeters = 3\n"
            ),
        },
        folders.load(), system
    )};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& wide = entry_of(plan.entries, LegacyPresetKind::Print, "My Wide Quality");
    REQUIRE(wide.outcome == Outcome::Imported);
    CHECK(wide.parent_match == ParentMatch::PrinterDefault);
    CHECK(wide.parent_name == "0.30mm QUALITY @MK3 0.6");
    CHECK(wide.reason.starts_with(
        "PrusaSlicer 3.0 has no preset like its parent \"0.15mm QUALITY @MK3\" for the printer \"My MK3S 0.6\": it is "
        "based on \"0.30mm QUALITY @MK3 0.6\", the default print preset of the printer. In PrusaSlicer 2.x it applied to "
        "the printers \"My MK3S\""
    ));
    CHECK(wide.reason.find("where PrusaSlicer 3.0 has another parent for it: it is imported for \"My MK3S 0.6\" only.")
          != std::string::npos);

    Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    const auto configs = written_printer_configs(folders);
    const Bundle bundle{folders.load()};
    const auto mk3s_06 = evaluate_config(bundle, config_named(configs, "My MK3S 0.6"));
    const auto* my_wide = find_print(mk3s_06, "My Wide Quality");
    REQUIRE(my_wide != nullptr);
    const auto* parent = find_print(mk3s_06, "0.30mm QUALITY @MK3 0.6");
    REQUIRE(parent != nullptr);
    CHECK(planned_preset(plan, "My Wide Quality").preset.variants.front().unconditional_inherits == std::vector<std::string>{parent->preset.id});
    const auto& wide_values = std::get<Slic3r::Domain::PrintSettings>(my_wide->preset.values);
    CHECK(wide_values.items.opt("perimeters").get<int>() == 3);
    // The values it does not set are those of its 2.x parent, a default acceleration too.
    const auto& parent_values = std::get<Slic3r::Domain::PrintSettings>(parent->preset.values);
    REQUIRE(parent_values.items.opt("default_acceleration").get<double>() == Catch::Approx(1000.));
    CHECK(wide_values.items.opt("default_acceleration").get<double>() == Catch::Approx(700.));
    const auto mk3s = evaluate_config(bundle, config_named(configs, "My MK3S"));
    const auto* quality_04 = find_print(mk3s, "0.15mm QUALITY @MK3 0.4");
    REQUIRE(quality_04 != nullptr);
    CHECK(quality_04->preset.id != parent->preset.id);
    CHECK(find_print(mk3s, "My Wide Quality") == nullptr);
}

TEST_CASE("Without legacy vendor profiles a printer without a preset of the name is reported", "[legacy_preset_import]")
{
    const PresetFolders folders;
    auto sources = Slic3r::Biz::Preset::read_legacy_config_bundle(fixture("legacy_2_9_7_bundle.ini"));
    sources.push_back(printer_like("My MK3S.ini", "My MK3S", {}));
    // A structural print, which PrusaSlicer 3.0 has for the MK4S, not for the MK3S.
    sources.push_back(source_of(
        LegacyPresetKind::Print, "My Structural",
        "compatible_printers =\ncompatible_printers_condition =\ninherits = 0.20mm STRUCTURAL @MK4S\nperimeters = 4\n"
    ));
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& structural = entry_of(plan.entries, LegacyPresetKind::Print, "My Structural");
    REQUIRE(structural.outcome == Outcome::Imported);
    CHECK(structural.parent_match == ParentMatch::ShortName);
    CHECK(structural.parent_name == "0.20mm STRUCTURAL @MK4S 0.4");
    CHECK(structural.reason.find(
              "In PrusaSlicer 2.x it applied to the printers \"My MK3S\" too, which offer no preset of its name without "
              "the printer suffix."
          ) != std::string::npos);
    CHECK(structural.reason.find("another parent") == std::string::npos);
}

// Physical printers: legacy_2_9_7_datadir/physical_printer has one for the imported printer "My MK3S"
// with an API key, one for "My Ender-3", which PrusaSlicer 3.0 cannot create.

namespace {

using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig;
using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage;
using Slic3r::Biz::PhysicalPrinter::PrinterUpload;

const std::string mk3s_api_key{"Xk7pQ2mVr9TzLw4n"};

const PhysicalPrinterConfig& stored_printer(const PhysicalPrinterStorage& storage, const std::string& name)
{
    const auto it = std::ranges::find_if(storage.all_printers(), [&](const auto& item) { return item.second.name == name; });
    REQUIRE(it != storage.all_printers().end());
    return it->second;
}

std::vector<std::string> stored_names(const fs::path& dir)
{
    std::vector<std::string> names;
    const PhysicalPrinterStorage storage{dir};
    for (const auto& [uuid, printer] : storage.all_printers())
        names.push_back(printer.name);
    return names;
}

} // namespace

TEST_CASE("Legacy physical printers are imported for the printer configurations of their printers", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{plan_data_dir(folders.load())};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);

    const auto& link = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link");
    CHECK(link.outcome == Outcome::Imported);
    CHECK(link.new_name == "My MK3S Link");
    CHECK(link.parent_name == "My MK3S");
    CHECK(
        link.reason
        == "Its printer configuration is \"My MK3S\" of the printer \"My MK3S\" of the import. Its print host: host_type = "
           "prusalink, print_host = 192.168.0.21, printhost_authorization_type = key, printhost_apikey = (set)."
    );
    CHECK(link.values.issues.empty());
    const auto& octopi = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My Ender-3 OctoPi");
    CHECK(octopi.outcome == Outcome::Skipped);
    CHECK(
        octopi.reason
        == "Its printer is not imported: \"My Ender-3\": PrusaSlicer 3.0 cannot create this printer yet: PrusaSlicer 3.0 "
           "has no printer model \"ENDER3\"."
    );
    // The report never shows a secret.
    CHECK(report.find(mk3s_api_key) == std::string::npos);
    CHECK(report.find("5B1F0C3A9E7D4C2B8A6F1E0D3C9B7A54") == std::string::npos);
    CHECK(
        report.find("physical_printer/My MK3S Link.ini: physical_printer \"My MK3S Link\": imported as \"My MK3S Link\"")
        != std::string::npos
    );

    // For the printer configuration of the imported printer, which is written before it.
    REQUIRE(plan.physical_printers.size() == 1);
    const auto& planned = plan.physical_printers.front();
    CHECK(plan.entries.at(planned.entry).name == "My MK3S Link");
    REQUIRE(planned.printer_config.has_value());
    const auto& config = plan.printer_configs.at(*planned.printer_config).hw_config;
    CHECK(config.name == "My MK3S");
    REQUIRE(planned.printer.hw_config.has_value());
    CHECK(planned.printer.hw_config->id == config.id);
    CHECK(planned.printer.uuid.empty());

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
    CHECK(entry_of(result.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link").outcome == Outcome::Imported);
    REQUIRE(result.physical_printer_files.size() == 1);
    const fs::path file{result.physical_printer_files.front()};
    CHECK(file.parent_path() == folders.physical_printers);
    // Nothing is selected.
    CHECK_FALSE(fs::exists(fs::path{folders.paths.user_config_path} / IO::PRESET_SELECTION_FILE_NAME));

    // As PrusaSlicer 3.0 loads it.
    const PhysicalPrinterStorage storage{folders.physical_printers};
    CHECK(storage.load_failures().empty());
    REQUIRE(storage.all_printers().size() == 1);
    const PhysicalPrinterConfig& printer{stored_printer(storage, "My MK3S Link")};
    CHECK(file.filename().string() == printer.uuid + ".json");
    CHECK(printer.host == "192.168.0.21");
    CHECK_FALSE(printer.is_runtime);
    REQUIRE(printer.hw_config.has_value());
    const auto configs = written_printer_configs(folders);
    const auto& written = config_named(configs, "My MK3S");
    CHECK(printer.hw_config->id == written.id);
    CHECK(printer.hw_config->name == "My MK3S");
    CHECK(printer.hw_config->has_same_values(written));
    REQUIRE(std::holds_alternative<PrinterUpload>(printer.payload));
    const auto& upload = std::get<PrinterUpload>(printer.payload);
    CHECK(upload.type == Slic3r::Domain::PrusaLink);
    CHECK(upload.auth_type == Slic3r::Domain::PrintHostAuthType::ApiKey);
    CHECK(upload.username.empty());
    CHECK(upload.password.empty());
    CHECK(upload.ca_file.empty());
    CHECK(upload.port.empty());
    CHECK_FALSE(upload.ssl_revoke_best_effort);
    // The credentials are stored as PrusaSlicer 3.0 stores them: in the file of the physical printer.
    CHECK(upload.api_key == mk3s_api_key);
    CHECK(read_file(file).find("\"physical_printer_api_key\": \"" + mk3s_api_key + "\"") != std::string::npos);
}

TEST_CASE("A legacy physical printer of the name of a physical printer of the user is numbered", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const auto sources = Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir"));
    REQUIRE(Slic3r::Biz::Preset::commit_legacy_preset_import(
                Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets()), folders.paths,
                folders.physical_printers
    )
                .physical_printer_files.size()
            == 1);

    // Again, with the physical printers of the user, in another letter case too.
    std::vector<std::string> names{stored_names(folders.physical_printers)};
    CHECK(names == std::vector<std::string>{"My MK3S Link"});
    names.push_back("my mk3s link (2)");
    const LegacyPresetImportPlan plan{
        Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets(), names)
    };
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& link = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link");
    CHECK(link.outcome == Outcome::Renamed);
    CHECK(link.new_name == "My MK3S Link (3)");
    // The printer configuration the import adds again for its printer.
    CHECK(link.reason.starts_with(
        "A physical printer named \"My MK3S Link\" exists already. Its printer configuration is \"My MK3S\" of the "
        "printer \"My MK3S\" of the import."
    ));
    REQUIRE(plan.physical_printers.size() == 1);
    CHECK(plan.physical_printers.front().printer_config.has_value());
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    CHECK(result.physical_printer_files.size() == 1);
    names = stored_names(folders.physical_printers);
    std::ranges::sort(names);
    CHECK(names == std::vector<std::string>{"My MK3S Link", "My MK3S Link (3)"});

    // Two physical printers of one name in an import.
    const std::string ini{read_file(fixture("legacy_2_9_7_datadir/physical_printer/My MK3S Link.ini"))};
    auto twice = sources;
    twice.push_back(LegacyPresetSource{
        .kind = LegacyPresetKind::PhysicalPrinter, .name = "my mk3s link", .origin = "my mk3s link.ini", .ini = ini
    });
    const LegacyPresetImportPlan twice_plan{
        Slic3r::Biz::Preset::plan_legacy_preset_import(twice, folders.load(), system_presets())
    };
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(twice_plan.entries));
    CHECK(entry_of(twice_plan.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link").new_name == "My MK3S Link");
    CHECK(entry_of(twice_plan.entries, LegacyPresetKind::PhysicalPrinter, "my mk3s link").new_name == "my mk3s link (2)");
}

TEST_CASE("A legacy physical printer for a printer configuration that cannot be saved is not saved", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const LegacyPresetImportPlan plan{plan_data_dir(folders.load())};
    REQUIRE(entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link").outcome == Outcome::Imported);
    const fs::path configs_file{fs::path{folders.paths.user_config_path} / IO::USER_PRINTER_CONFIGS_FILE_NAME};
    write_file(configs_file, "{\"version\": 1000, \"printer_configs\": []}");
    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
    const auto& link = entry_of(result.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link");
    CHECK(link.outcome == Outcome::Failed);
    CHECK(
        link.reason
        == "The printer configuration \"My MK3S\" it is for cannot be saved: the file " + configs_file.string()
            + " was written by a newer version of PrusaSlicer."
    );
    CHECK(result.physical_printer_files.empty());
    CHECK(stored_names(folders.physical_printers).empty());
}

TEST_CASE("A legacy physical printer is imported for a system printer of the vendor profiles", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const std::vector<LegacyPresetSource> sources{
        // A digest password in the password store of the system.
        source_of(
            LegacyPresetKind::PhysicalPrinter, "MK4S Digest",
            "host_type = prusalink\n"
            "preset_name = Original Prusa MK4S 0.4 nozzle\n"
            "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
            "print_host = 192.168.0.30\n"
            "printer_technology = FFF\n"
            "printhost_apikey = \n"
            "printhost_authorization_type = user\n"
            "printhost_cafile = \n"
            "printhost_password = stored\n"
            "printhost_port = \n"
            "printhost_ssl_ignore_revoke = 1\n"
            "printhost_user = maker\n"
        ),
        // For printers 3.0 cannot create first.
        source_of(
            LegacyPresetKind::PhysicalPrinter, "Workshop",
            "host_type = octoprint\n"
            "preset_name = Creality Ender-3 (0.4 mm nozzle)\n"
            "preset_names = \"Creality Ender-3 (0.4 mm nozzle)\";\"My Missing\";\"Original Prusa MK4S 0.4 nozzle\";"
            "\"Original Prusa i3 MK3S & MK3S+\"\n"
            "print_host = https://workshop.local\n"
            "printer_technology = FFF\n"
            "printhost_apikey = 0D1E2F3A4B5C6D7E\n"
            "printhost_authorization_type = key\n"
            "printhost_cafile = \n"
            "printhost_password = \n"
            "printhost_port = 8443\n"
            "printhost_ssl_ignore_revoke = 0\n"
            "printhost_user = \n"
        ),
        // OctoPrint for an SLA printer is the SL1 host of PrusaSlicer 2.x.
        source_of(
            LegacyPresetKind::PhysicalPrinter, "SL1S OctoPrint",
            "host_type = octoprint\n"
            "preset_name = Original Prusa SL1S SPEED\n"
            "preset_names = \"Original Prusa SL1S SPEED\"\n"
            "print_host = 192.168.0.40\n"
            "printer_technology = SLA\n"
            "printhost_apikey = 9C8B7A6F5E4D3C2B\n"
            "printhost_authorization_type = key\n"
        ),
        source_of(
            LegacyPresetKind::PhysicalPrinter, "Connect",
            "host_type = prusaconnect\n"
            "preset_name = Original Prusa MK4S 0.4 nozzle\n"
            "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
            "print_host = https://connect.prusa3d.com\n"
            "printer_technology = FFF\n"
        ),
        source_of(
            LegacyPresetKind::PhysicalPrinter, "Unknown Host",
            "host_type = elsewhere\n"
            "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
            "print_host = 192.168.0.50\n"
            "unknown_key = 1\n"
        ),
        source_of(LegacyPresetKind::PhysicalPrinter, "Nothing", "host_type = prusalink\nprint_host = 192.168.0.60\n"),
    };
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    REQUIRE(plan.printer_configs.size() == 2);
    const std::string mk4s_config{plan.printer_configs[0].hw_config.name};

    const auto& digest = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "MK4S Digest");
    CHECK(digest.outcome == Outcome::Imported);
    CHECK(
        digest.reason
        == "The printer configuration \"" + mk4s_config
            + "\" of the system printer \"Original Prusa MK4S 0.4 nozzle\" is added for it. Its print host: host_type = "
              "prusalink, print_host = 192.168.0.30, printhost_authorization_type = user, printhost_user = maker."
    );
    // Not imported: not in the summary of the print host, nor an imported key.
    CHECK(std::ranges::find(digest.values.imported_keys, "printhost_password") == digest.values.imported_keys.end());
    const Slic3r::Biz::LegacyImportIssue* password{find_issue(digest, "printhost_password")};
    REQUIRE(password != nullptr);
    CHECK(password->kind == Slic3r::Biz::LegacyImportIssue::Kind::Dropped);
    CHECK(password->original_value == "(set)");

    const auto& workshop = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Workshop");
    CHECK(workshop.outcome == Outcome::Imported);
    CHECK(
        workshop.reason
        == "Its printer configuration is \"" + mk4s_config
            + "\" added for the physical printer \"MK4S Digest\". The printers it lists before are not imported: "
              "\"Creality Ender-3 (0.4 mm nozzle)\": PrusaSlicer 3.0 cannot create this printer yet: PrusaSlicer 3.0 has no "
              "printer model \"ENDER3\". \"My Missing\": the import has no printer of the name. It was for the printers "
              "\"Original Prusa i3 MK3S & MK3S+\" too: a physical printer of PrusaSlicer 3.0 is for one printer "
              "configuration. Its print host: host_type = octoprint, print_host = https://workshop.local, printhost_port = "
              "8443, printhost_authorization_type = key, printhost_apikey = (set)."
    );
    const auto& sl1s = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "SL1S OctoPrint");
    CHECK(sl1s.outcome == Outcome::Imported);
    // The type stored, and the 2.x type.
    CHECK(sl1s.reason.find("Its print host: host_type = sl1 (from octoprint, as PrusaSlicer 2.x sends to an SLA printer of it), ")
          != std::string::npos);
    const auto& connect = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Connect");
    CHECK(connect.outcome == Outcome::Skipped);
    CHECK(
        connect.reason
        == "A Prusa Connect printer: PrusaSlicer 3.0 has the printers of the Prusa Account, it is not imported."
    );
    const auto& unknown = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Unknown Host");
    CHECK(unknown.outcome == Outcome::Imported);
    const Slic3r::Biz::LegacyImportIssue* host_type{find_issue(unknown, "host_type")};
    REQUIRE(host_type != nullptr);
    CHECK(host_type->kind == Slic3r::Biz::LegacyImportIssue::Kind::Invalid);
    const Slic3r::Biz::LegacyImportIssue* unknown_key{find_issue(unknown, "unknown_key")};
    REQUIRE(unknown_key != nullptr);
    CHECK(unknown_key->kind == Slic3r::Biz::LegacyImportIssue::Kind::Dropped);
    // The summary of the print host has the value used, marked as the default.
    CHECK(unknown.reason.ends_with(
        "Its print host: host_type = prusalink (the default, its value cannot be read), print_host = 192.168.0.50."
    ));
    CHECK(std::ranges::find(unknown.values.imported_keys, "host_type") == unknown.values.imported_keys.end());
    const auto& nothing = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Nothing");
    CHECK(nothing.outcome == Outcome::Skipped);
    CHECK(nothing.reason == "It is for no printer.");
    CHECK(report.find("0D1E2F3A4B5C6D7E") == std::string::npos);
    CHECK(report.find("9C8B7A6F5E4D3C2B") == std::string::npos);

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
    CHECK(result.physical_printer_files.size() == 4);
    const PhysicalPrinterStorage storage{folders.physical_printers};
    REQUIRE(storage.all_printers().size() == 4);
    const auto configs = written_printer_configs(folders);
    REQUIRE(configs.size() == 2);

    const auto& digest_printer = stored_printer(storage, "MK4S Digest");
    const auto& digest_upload = std::get<PrinterUpload>(digest_printer.payload);
    CHECK(digest_upload.auth_type == Slic3r::Domain::PrintHostAuthType::Digest);
    CHECK(digest_upload.username == "maker");
    // Not the word "stored": the password has to be entered again.
    CHECK(digest_upload.password.empty());
    CHECK(digest_upload.ssl_revoke_best_effort);
    REQUIRE(digest_printer.hw_config.has_value());
    CHECK(digest_printer.hw_config->id == config_named(configs, mk4s_config).id);

    const auto& workshop_printer = stored_printer(storage, "Workshop");
    const auto& workshop_upload = std::get<PrinterUpload>(workshop_printer.payload);
    CHECK(workshop_upload.type == Slic3r::Domain::OctoPrint);
    CHECK(workshop_upload.api_key == "0D1E2F3A4B5C6D7E");
    CHECK(workshop_upload.port == "8443");
    CHECK(workshop_printer.host == "https://workshop.local");
    REQUIRE(workshop_printer.hw_config.has_value());
    CHECK(workshop_printer.hw_config->id == digest_printer.hw_config->id);

    const auto& sl1s_printer = stored_printer(storage, "SL1S OctoPrint");
    CHECK(std::get<PrinterUpload>(sl1s_printer.payload).type == Slic3r::Domain::SL1Host);
    REQUIRE(sl1s_printer.hw_config.has_value());
    CHECK(sl1s_printer.hw_config->id == plan.printer_configs[1].hw_config.id);
    CHECK(std::get<PrinterUpload>(stored_printer(storage, "Unknown Host").payload).type == Slic3r::Domain::PrusaLink);

    // Again: the printer configuration of the system printer exists now (the application has the
    // printer configurations of the user in its bundle).
    std::vector<std::string> names;
    for (const auto& [uuid, printer] : storage.all_printers())
        names.push_back(printer.name);
    Bundle bundle{folders.load()};
    for (const auto& config : configs)
        bundle.printer_configs.emplace(config.id, config);
    const LegacyPresetImportPlan again{
        Slic3r::Biz::Preset::plan_legacy_preset_import({sources[0]}, bundle, system_presets(), names)
    };
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(again.entries));
    CHECK(again.printer_configs.empty());
    REQUIRE(again.physical_printers.size() == 1);
    CHECK_FALSE(again.physical_printers.front().printer_config.has_value());
    CHECK(again.physical_printers.front().printer.hw_config->id == digest_printer.hw_config->id);
    CHECK(again.entries.front().new_name == "MK4S Digest (2)");
    CHECK(again.entries.front().reason.starts_with(
        "A physical printer named \"MK4S Digest\" exists already. Its printer configuration \"" + mk4s_config
        + "\" of the printer \"Original Prusa MK4S 0.4 nozzle\" exists already."
    ));
}

namespace {

// A physical printer for the system printer "Original Prusa MK4S 0.4 nozzle" of the vendor profiles,
// with other values.
LegacyPresetSource mk4s_physical_printer(const std::string& name, const std::string& values)
{
    return source_of(
        LegacyPresetKind::PhysicalPrinter, name,
        "preset_name = Original Prusa MK4S 0.4 nozzle\n"
        "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
        "printer_technology = FFF\n"
            + values
    );
}

void remove_variants_named(Slic3r::Domain::Preset::PresetNode& node, const std::string& name)
{
    std::erase_if(node.variants, [&name](const Slic3r::Domain::Preset::PresetNode& variant) { return variant.name == name; });
    for (Slic3r::Domain::Preset::PresetNode& variant : node.variants)
        remove_variants_named(variant, name);
}

} // namespace

TEST_CASE("The user information of a print host URL of a legacy physical printer is not reported", "[legacy_preset_import]")
{
    const std::string secret{"Pr0xy-S3cret"};
    const auto host = [](const std::string& value) { return Slic3r::Biz::legacy_displayed_value("print_host", value); };
    // A print host with an "@" is shown from its last "@", whatever the form of the URL (with or
    // without a scheme, any number of slashes, a backslash in a domain login).
    CHECK(host("maker:" + secret + "@octopi.local") == "(set)@octopi.local");
    CHECK(host("https://maker:" + secret + "@octopi.local:8443/api") == "(set)@octopi.local:8443/api");
    CHECK(host("https://maker:" + secret + "@octopi.local:8443/api?a=b@c") == "(set)@c");
    CHECK(host("https://OFFICE\\maker:" + secret + "@octopi.local/") == "(set)@octopi.local/");
    CHECK(host("/maker:" + secret + "@octopi.local") == "(set)@octopi.local");
    CHECK(host("https:///maker:" + secret + "@octopi.local") == "(set)@octopi.local");
    CHECK(host("http:maker:" + secret + "@octopi.local") == "(set)@octopi.local");
    CHECK(
        Slic3r::Biz::legacy_displayed_value("octoprint_host", "http:////maker:" + secret + "@octopi.local/x@y") == "(set)@y"
    );
    CHECK(host("https://octopi.local/") == "https://octopi.local/");
    // Another value: the user information after "://".
    const auto notes = [](const std::string& value) { return Slic3r::Biz::legacy_displayed_value("notes", value); };
    CHECK(notes("see http://maker:" + secret + "@octopi.local") == "see http://(set)@octopi.local");
    CHECK(notes("see https:///maker:" + secret + "@octopi.local and more") == "see https://(set)@octopi.local and more");
    CHECK(notes("https://OFFICE\\maker:" + secret + "@octopi.local/ or http://octopi.local/") == "https://(set)@octopi.local/ or http://octopi.local/");
    CHECK(notes("maker@octopi.local") == "maker@octopi.local");
    CHECK(notes("http://octopi.local/ maker@octopi.local") == "http://octopi.local/ maker@octopi.local");
    // A file URL is a path.
    CHECK(Slic3r::Biz::legacy_displayed_value("printhost_cafile", "file:///a@b/c.ini") == "file:///a@b/c.ini");
    CHECK(notes("see FILE:///a@b/c.ini") == "see FILE:///a@b/c.ini");

    const PresetFolders folders;
    const std::string url{"https://maker:" + secret + "@octopi.local:8443/"};
    const std::string extra_slash_url{"https:///maker:" + secret + "@octopi.local:8443/"};
    const std::string domain_url{"https://OFFICE\\maker:" + secret + "@octopi.local/"};
    const std::string slash_url{"/maker:" + secret + "@octopi.home"};
    const std::vector<LegacyPresetSource> sources{
        // Behind a reverse proxy with basic authentication, as the tooltip of PrusaSlicer 2.9 suggests.
        mk4s_physical_printer("Proxy", "host_type = octoprint\nprint_host = " + url + "\nprinthost_apikey = 0A1B2C3D4E5F\n"),
        // With an extra slash, which PrusaSlicer 2.9 keeps and libcurl accepts.
        mk4s_physical_printer("Extra Slash", "host_type = octoprint\nprint_host = " + extra_slash_url + "\n"),
        // An Active Directory login (DOMAIN\user), which libcurl takes as the user name. PrusaSlicer
        // 2.9 writes the backslash escaped.
        mk4s_physical_printer(
            "Domain", "host_type = octoprint\nprint_host = " + boost::replace_all_copy(domain_url, "\\", "\\\\") + "\n"
        ),
        // No scheme and a leading slash: PrusaSlicer 2.9 sends to "http://" and the host.
        mk4s_physical_printer("Leading Slash", "host_type = octoprint\nprint_host = " + slash_url + "\n"),
        // The key of an older PrusaSlicer, not used (the file has print_host too).
        mk4s_physical_printer(
            "Alias", "host_type = octoprint\noctoprint_host = " + extra_slash_url + "\nprint_host = 192.168.0.77\n"
        ),
        // A value that cannot be read is reported too.
        mk4s_physical_printer("Broken", "host_type = http://maker:" + secret + "@octopi.local\nprint_host = " + url + "\n"),
    };
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    CHECK(report.find(secret) == std::string::npos);
    CHECK(report.find("print_host = (set)@octopi.local:8443/") != std::string::npos);
    CHECK(report.find("print_host = (set)@octopi.local/") != std::string::npos);
    CHECK(report.find("print_host = (set)@octopi.home") != std::string::npos);
    CHECK(report.find("OFFICE") == std::string::npos);
    const Slic3r::Biz::LegacyImportIssue* alias{find_issue(entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Alias"), "octoprint_host")};
    REQUIRE(alias != nullptr);
    CHECK(alias->original_value == "(set)@octopi.local:8443/");
    const Slic3r::Biz::LegacyImportIssue* host_type{find_issue(entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Broken"), "host_type")};
    REQUIRE(host_type != nullptr);
    CHECK(host_type->kind == Slic3r::Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(host_type->original_value == "http://(set)@octopi.local");

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    const std::string commit_report{Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries)};
    INFO(commit_report);
    CHECK(commit_report.find(secret) == std::string::npos);
    CHECK(commit_report.find("print_host = (set)@octopi.local:8443/") != std::string::npos);
    CHECK(commit_report.find("print_host = (set)@octopi.local/") != std::string::npos);
    CHECK(commit_report.find("OFFICE") == std::string::npos);
    // The physical printer has the URL as it was.
    const PhysicalPrinterStorage storage{folders.physical_printers};
    CHECK(stored_printer(storage, "Proxy").host == url);
    CHECK(stored_printer(storage, "Broken").host == url);
    CHECK(stored_printer(storage, "Extra Slash").host == extra_slash_url);
    CHECK(stored_printer(storage, "Domain").host == domain_url);
    CHECK(stored_printer(storage, "Leading Slash").host == slash_url);
}

TEST_CASE("A physical printer of a system printer in a legacy config bundle is found by its 2.9 name", "[legacy_preset_import]")
{
    // As PrusaSlicer 2.9.7 exports a config bundle with physical printers: the physical printer of a
    // system printer, and no section of the system printer.
    const PresetFolders folders;
    const fs::path bundle_file{folders.temp / "bundle.ini"};
    const std::string host{
        "host_type = prusalink\n"
        "print_host = 192.168.0.80\n"
        "printer_technology = FFF\n"
        "printhost_apikey =\n"
        "printhost_authorization_type = user\n"
        "printhost_cafile =\n"
        "printhost_password = 3xport-Pw\n"
        "printhost_port =\n"
        "printhost_ssl_ignore_revoke = 0\n"
        "printhost_user = maker\n"
    };
    write_file(
        bundle_file,
        "# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"
        "\n"
        "[print:My Speed]\n"
        "inherits = 0.20mm SPEED @MK4S 0.4\n"
        "perimeters = 4\n"
        "\n"
        "[physical_printer:MK4S Link]\n"
        "preset_name = Original Prusa MK4S 0.4 nozzle\n"
        "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
            + host
            + "\n"
              "[physical_printer:Mystery Link]\n"
              "preset_name = Original Prusa MK4S 0.45 nozzle\n"
              "preset_names = \"Original Prusa MK4S 0.45 nozzle\"\n"
            + host
            + "\n"
              "[physical_printer:Single Link]\n"
              "preset_name = Original Prusa i3 MK3S & MK3S+ MMU2S Single\n"
              "preset_names = \"Original Prusa i3 MK3S & MK3S+ MMU2S Single\"\n"
            + host
            + "\n"
              "[presets]\n"
              "filament = Prusament PLA\n"
              "physical_printer = MK4S Link\n"
              "print = My Speed\n"
              "printer = Original Prusa MK4S 0.4 nozzle\n"
    );
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_config_bundle(bundle_file), folders.load()
    )};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    CHECK(report.find("3xport-Pw") == std::string::npos);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Print, "My Speed").outcome == Outcome::Imported);

    // The printer model and nozzle of its 2.9 name, as a 2.x printer of them is imported.
    const auto& link = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "MK4S Link");
    CHECK(link.outcome == Outcome::Imported);
    REQUIRE(plan.printer_configs.size() == 1);
    const auto& config = plan.printer_configs.front().hw_config;
    CHECK(
        link.reason
        == "Its printer \"Original Prusa MK4S 0.4 nozzle\" is identified by its name of PrusaSlicer 2.x as the printer model "
           "\"MK4S\" with a 0.4 mm nozzle. The printer configuration \"" + config.name
            + "\" of the system printer \"Original Prusa MK4S 0.4 nozzle\" is added for it. Its print host: host_type = "
              "prusalink, print_host = 192.168.0.80, printhost_authorization_type = user, printhost_user = maker, "
              "printhost_password = (set)."
    );
    CHECK(config.template_id == std::optional<std::string>{"mk4s"});
    REQUIRE(config.tools.size() == 1);
    CHECK(std::get<double>(config.tools.front().features.at("nozzle_diameter")) == Catch::Approx(0.4));
    CHECK_FALSE(std::get<bool>(config.tools.front().features.at("nozzle_high_flow")));
    REQUIRE(plan.physical_printers.size() == 1);
    CHECK(plan.physical_printers.front().printer.hw_config->id == config.id);

    // A name of no system printer.
    const auto& mystery = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Mystery Link");
    CHECK(mystery.outcome == Outcome::Skipped);
    CHECK(
        mystery.reason
        == "Its printer is not imported: \"Original Prusa MK4S 0.45 nozzle\": the config bundle has no printer of the name: a "
           "config bundle of PrusaSlicer 2.x has no system printers, so which printer it is cannot be determined. Import the "
           "data directory of PrusaSlicer 2.x instead."
    );

    // A multi-material printer in its single material mode, which a printer configuration of
    // PrusaSlicer 3.0 does not have.
    const auto& single = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Single Link");
    CHECK(single.outcome == Outcome::Skipped);
    CHECK(
        single.reason
        == "Its printer is not imported: \"Original Prusa i3 MK3S & MK3S+ MMU2S Single\": PrusaSlicer 3.0 cannot create the "
           "MMU single mode of this printer yet."
    );

    const auto result = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(result.entries));
    REQUIRE(result.physical_printer_files.size() == 1);
    const PhysicalPrinterStorage storage{folders.physical_printers};
    const auto& printer = stored_printer(storage, "MK4S Link");
    REQUIRE(printer.hw_config.has_value());
    CHECK(printer.hw_config->id == config_named(written_printer_configs(folders), config.name).id);
    CHECK(std::get<PrinterUpload>(printer.payload).password == "3xport-Pw");
}

TEST_CASE("The 2.9 names of the system printers of PrusaSlicer 3.0 are as PrusaSlicer 2.9.7 names them", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const auto printers = Slic3r::Biz::Preset::legacy_stock_printers(folders.load());
    const auto find = [&printers](const std::string& name) -> const Slic3r::Biz::Preset::LegacyStockPrinter* {
        const auto it = std::ranges::find_if(printers, [&name](const auto& p) { return p.name == name; });
        return it == printers.end() ? nullptr : &*it;
    };
    // Names of the printer sections of the vendor profile PrusaResearch.ini of PrusaSlicer 2.9.7.
    for (const std::string name :
         {"Original Prusa MK4S 0.4 nozzle", "Original Prusa MK4S HF0.6 nozzle", "Original Prusa MK4S MMU3 0.4 nozzle",
          "Original Prusa i3 MK3S & MK3S+", "Original Prusa i3 MK3S & MK3S+ 0.6 nozzle",
          "Original Prusa i3 MK3S & MK3S+ MMU2S Single", "Original Prusa MINI & MINI+ Input Shaper 0.25 nozzle",
          "Original Prusa XL - 5T Input Shaper HF0.4 nozzle", "Original Prusa MK4 MMU3 HF0.4 nozzle",
          "Prusa CORE One 0.4 nozzle", "Original Prusa SL1S SPEED"}) {
        CAPTURE(name);
        CHECK(find(name) != nullptr);
    }
    const auto* mk4s = find("Original Prusa MK4S HF0.6 nozzle");
    REQUIRE(mk4s != nullptr);
    CHECK(mk4s->printer_model == "MK4S");
    CHECK(mk4s->nozzle_diameter == std::optional<double>{0.6});
    CHECK(mk4s->nozzle_high_flow);
    const auto* xl = find("Original Prusa XL - 5T Input Shaper HF0.4 nozzle");
    REQUIRE(xl != nullptr);
    CHECK(xl->printer_model == "XL5IS");
    CHECK(xl->tool_count == 5);
    CHECK(find("Original Prusa i3 MK3S & MK3S+ 0.4 nozzle") == nullptr);
    const auto* single = find("Original Prusa i3 MK3S & MK3S+ MMU2S Single");
    REQUIRE(single != nullptr);
    CHECK(single->printer_model == "MK3SMMU2S");
    CHECK(single->single_mode);
    const auto* mmu = find("Original Prusa i3 MK3S & MK3S+ MMU2S");
    REQUIRE(mmu != nullptr);
    CHECK_FALSE(mmu->single_mode);
    CHECK_FALSE(find("Original Prusa MK4S 0.4 nozzle")->single_mode);
}

TEST_CASE("A legacy physical printer of a system printer gets the printer model of the vendor of its 2.9 name", "[legacy_preset_import]")
{
    // Another vendor, first by its id, has the printer models of PrusaResearch but no printer presets.
    const PresetFolders folders;
    Bundle bundle{folders.load()};
    Slic3r::Domain::Preset::VendorBundle other{bundle.vendor_bundles.at("PrusaResearch")};
    other.vendor_data.info.id = "AAVendor";
    other.presets = {};
    other.preset_names = {};
    other.printer_configs = {};
    bundle.vendor_bundles.emplace("AAVendor", std::move(other));
    REQUIRE(bundle.vendor_bundles.begin()->first == "AAVendor");

    const fs::path bundle_file{folders.temp / "bundle.ini"};
    write_file(
        bundle_file,
        "# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"
        "\n"
        "[physical_printer:MK4S Link]\n"
        "host_type = prusalink\n"
        "preset_name = Original Prusa MK4S 0.4 nozzle\n"
        "preset_names = \"Original Prusa MK4S 0.4 nozzle\"\n"
        "print_host = 192.168.0.80\n"
        "printer_technology = FFF\n"
        "printhost_apikey = 0A1B2C3D4E5F\n"
        "printhost_authorization_type = key\n"
        "printhost_cafile =\n"
        "printhost_password =\n"
        "printhost_port =\n"
        "printhost_ssl_ignore_revoke = 0\n"
        "printhost_user =\n"
        "\n"
        "[presets]\n"
        "physical_printer = MK4S Link\n"
        "printer = Original Prusa MK4S 0.4 nozzle\n"
    );
    const auto stock = Slic3r::Biz::Preset::legacy_stock_printers(bundle);
    const auto mk4s = std::ranges::find_if(stock, [](const auto& p) { return p.name == "Original Prusa MK4S 0.4 nozzle"; });
    REQUIRE(mk4s != stock.end());
    CHECK(mk4s->vendor_id == "PrusaResearch");

    const LegacyPresetImportPlan plan{
        Slic3r::Biz::Preset::plan_legacy_preset_import(Slic3r::Biz::Preset::read_legacy_config_bundle(bundle_file), bundle)
    };
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    CHECK(entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "MK4S Link").outcome == Outcome::Imported);
    REQUIRE(plan.physical_printers.size() == 1);
    REQUIRE(plan.physical_printers.front().printer.hw_config.has_value());
    CHECK(plan.physical_printers.front().printer.hw_config->vendor_id == "PrusaResearch");
}

TEST_CASE("A legacy MMU printer in its single material mode is not imported", "[legacy_preset_import]")
{
    // The data directory of the fixture with the stock printer "Original Prusa i3 MK3S & MK3S+ MMU2S
    // Single" of the installed vendor profile (single_extruder_multi_material = 0 on the printer model
    // MK3SMMU2S): a physical printer of it, a user printer inheriting it, a physical printer and a
    // print preset of the user printer.
    const PresetFolders folders;
    const fs::path data_dir{folders.temp / "datadir"};
    // The root first: the iteration may yield a file of the root before any folder.
    fs::create_directories(data_dir);
    for (const fs::directory_entry& item : fs::recursive_directory_iterator(fixture("legacy_2_9_7_datadir"))) {
        const fs::path target{data_dir / fs::relative(item.path(), fixture("legacy_2_9_7_datadir"))};
        if (fs::is_directory(item.path()))
            fs::create_directories(target);
        else
            fs::copy_file(item.path(), target);
    }
    const std::string generated{"# generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n"};
    const auto physical_printer = [&](const std::string& name, const std::string& printer) {
        write_file(
            data_dir / "physical_printer" / (name + ".ini"),
            generated + "host_type = prusalink\npreset_name = " + printer + "\npreset_names = \"" + printer
                + "\"\nprint_host = 192.168.0.31\nprinter_technology = FFF\nprinthost_apikey = Mm9Sg1Lk4Qp7Wd2Z\n"
                  "printhost_authorization_type = key\nprinthost_cafile =\nprinthost_password =\nprinthost_port =\n"
                  "printhost_ssl_ignore_revoke = 0\nprinthost_user =\n"
        );
    };
    physical_printer("My Single Link", "Original Prusa i3 MK3S & MK3S+ MMU2S Single");
    physical_printer("My Single Box", "My MK3S Single");
    write_file(
        data_dir / "printer" / "My MK3S Single.ini",
        generated + "inherits = Original Prusa i3 MK3S & MK3S+ MMU2S Single\nmax_print_height = 200\n"
    );
    write_file(
        data_dir / "print" / "My Single Quality.ini",
        generated + "compatible_printers = \"My MK3S Single\"\ncompatible_printers_condition =\n"
                    "inherits = 0.15mm QUALITY @MK3\nperimeters = 4\n"
    );

    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(data_dir), folders.load(),
        Slic3r::Biz::Preset::read_legacy_system_presets(data_dir)
    )};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    const std::string reason{"PrusaSlicer 3.0 cannot create the MMU single mode of this printer yet."};
    // The stock printer, found in the vendor profile.
    const auto& link = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My Single Link");
    CHECK(link.outcome == Outcome::Skipped);
    CHECK(link.reason == "Its printer is not imported: \"Original Prusa i3 MK3S & MK3S+ MMU2S Single\": " + reason);
    // The user printer and what is for it only.
    const auto& printer = entry_of(plan.entries, LegacyPresetKind::Printer, "My MK3S Single");
    CHECK(printer.outcome == Outcome::Skipped);
    CHECK(printer.reason == reason);
    const auto& box = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My Single Box");
    CHECK(box.outcome == Outcome::Skipped);
    CHECK(box.reason == "Its printer is not imported: \"My MK3S Single\": " + reason);
    const auto& print = entry_of(plan.entries, LegacyPresetKind::Print, "My Single Quality");
    CHECK(print.outcome == Outcome::Skipped);
    CHECK(print.reason.find("\"My MK3S Single\"") != std::string::npos);
    // No printer configuration with a feeder is planned.
    for (const auto& config : plan.printer_configs)
        CHECK(config.hw_config.feeders.empty());
    for (const auto& planned : plan.physical_printers) {
        REQUIRE(planned.printer.hw_config.has_value());
        CHECK(planned.printer.hw_config->feeders.empty());
    }
    // The rest of the data directory is imported as without them.
    CHECK(entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "My MK3S Link").outcome == Outcome::Imported);
    CHECK(entry_of(plan.entries, LegacyPresetKind::Printer, "My MK3S").outcome == Outcome::Imported);
}

TEST_CASE("A legacy physical printer file is written where the physical printers are not loaded from", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const std::string first_id{"0f3c6a2e-1b7d-4e59-8a14-6c2d9e0b7f31"};
    const fs::path stage_dir{Slic3r::Biz::Preset::legacy_physical_printer_stage_dir(folders.physical_printers, first_id)};
    CHECK(stage_dir == folders.temp / (".physical_printer.importing-" + first_id));
    CHECK(Slic3r::Biz::Preset::legacy_physical_printer_stage_dir(folders.physical_printers / "", first_id) == stage_dir);

    // The folder of an import that was stopped, with a physical printer written but not published.
    const LegacyPresetImportPlan plan{plan_data_dir(folders.load())};
    REQUIRE(plan.physical_printers.size() == 1);
    Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig unpublished{plan.physical_printers.front().printer};
    unpublished.uuid = "5d7e2b1c-9a4f-4c3e-b8d6-1f0a2c3e4b5d";
    unpublished.name = "Unpublished";
    write_file(stage_dir / (unpublished.uuid + ".json"), Slic3r::Biz::PhysicalPrinter::printer_to_json(unpublished).dump(2));
    fs::create_directories(folders.physical_printers);
    {
        const PhysicalPrinterStorage storage{folders.physical_printers};
        CHECK(storage.all_printers().empty());
        CHECK(storage.load_failures().empty());
    }

    // Two imports one after the other into the same folder: each publishes with a folder of its
    // own, which it removes; the folder of the stopped import is left as it is.
    const auto first = Slic3r::Biz::Preset::commit_legacy_preset_import(plan, folders.paths, folders.physical_printers);
    CHECK(first.physical_printer_files.size() == 1);
    const LegacyPresetImportPlan again{Slic3r::Biz::Preset::plan_legacy_preset_import(
        Slic3r::Biz::Preset::read_legacy_data_dir(fixture("legacy_2_9_7_datadir")), folders.load(), system_presets(),
        stored_names(folders.physical_printers)
    )};
    const auto second = Slic3r::Biz::Preset::commit_legacy_preset_import(again, folders.paths, folders.physical_printers);
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(second.entries));
    CHECK(second.physical_printer_files.size() == 1);
    std::vector<std::string> names{stored_names(folders.physical_printers)};
    std::ranges::sort(names);
    CHECK(names == std::vector<std::string>{"My MK3S Link", "My MK3S Link (2)"});
    CHECK(fs::exists(stage_dir / (unpublished.uuid + ".json")));
    std::vector<std::string> stages;
    for (const auto& item : fs::directory_iterator{folders.temp})
        if (item.path().filename().string().starts_with(".physical_printer.importing"))
            stages.push_back(item.path().filename().string());
    CHECK(stages == std::vector<std::string>{stage_dir.filename().string()});
}

TEST_CASE("A legacy physical printer is for the first of its printers PrusaSlicer 3.0 offers presets for", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // The hardware of the MK4S, but no printer preset for it (as a partial vendor bundle may have).
    Bundle bundle{folders.load()};
    auto& printers = bundle.vendor_bundles.at("PrusaResearch").presets.at(Slic3r::Domain::Preset::PresetKind::FdmPrinter);
    for (Slic3r::Domain::Preset::RootPresetNode& printer : printers)
        remove_variants_named(printer, "Original Prusa MK4S");
    const std::vector<LegacyPresetSource> sources{source_of(
        LegacyPresetKind::PhysicalPrinter, "Workshop",
        "host_type = prusalink\n"
        "preset_names = \"Original Prusa MK4S 0.4 nozzle\";\"Original Prusa i3 MK3S & MK3S+\"\n"
        "print_host = 192.168.0.90\n"
    )};
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, bundle, system_presets())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& workshop = plan.entries.front();
    CHECK(workshop.outcome == Outcome::Imported);
    REQUIRE(plan.physical_printers.size() == 1);
    REQUIRE(plan.printer_configs.size() == 1);
    const auto& config = plan.printer_configs.front().hw_config;
    CHECK(config.template_id == std::optional<std::string>{"mk3s"});
    CHECK(plan.physical_printers.front().printer.hw_config->id == config.id);
    CHECK(workshop.reason.find(
              "The printers it lists before are not imported: \"Original Prusa MK4S 0.4 nozzle\": PrusaSlicer 3.0 offers no "
              "system printer preset with print presets for its printer configuration \"Prusa MK4S 0.4\"."
          )
          != std::string::npos);
}

TEST_CASE("Legacy physical printer keys are read as PrusaSlicer 2.9 reads them", "[legacy_preset_import]")
{
    const PresetFolders folders;
    const std::vector<LegacyPresetSource> sources{
        // preset_name of an older PrusaSlicer, a list (PrusaSlicer 2.9 writes the printers separated
        // by ";" into it).
        source_of(
            LegacyPresetKind::PhysicalPrinter, "Older",
            "host_type = prusalink\n"
            "preset_name = Original Prusa MK4S 0.4 nozzle;Original Prusa i3 MK3S & MK3S+\n"
            "print_host = 192.168.0.71\n"
        ),
        // preset_names wins, also when it is written after preset_name; an empty one does not.
        source_of(
            LegacyPresetKind::PhysicalPrinter, "Both",
            "host_type = prusalink\n"
            "preset_name = Original Prusa MK4S 0.4 nozzle;Original Prusa i3 MK3S & MK3S+\n"
            "preset_names = \"Original Prusa i3 MK3S & MK3S+\"\n"
            "print_host = 192.168.0.72\n"
        ),
        source_of(
            LegacyPresetKind::PhysicalPrinter, "Empty List",
            "host_type = prusalink\n"
            "preset_name = Original Prusa i3 MK3S & MK3S+\n"
            "preset_names = \n"
            "print_host = 192.168.0.73\n"
        ),
        // The keys of the print host of an older PrusaSlicer.
        source_of(
            LegacyPresetKind::PhysicalPrinter, "OctoPrint",
            "host_type = octoprint\n"
            "octoprint_apikey = 7E6D5C4B3A29\n"
            "octoprint_cafile = /etc/ssl/certs/octopi.pem\n"
            "octoprint_host = 192.168.0.74\n"
            "preset_name = Original Prusa MK4S 0.4 nozzle\n"
        ),
        // Both keys: the key of PrusaSlicer 2.9 is used.
        source_of(
            LegacyPresetKind::PhysicalPrinter, "OctoPrint Both",
            "host_type = octoprint\n"
            "octoprint_host = 192.168.0.75\n"
            "preset_name = Original Prusa MK4S 0.4 nozzle\n"
            "print_host = 192.168.0.76\n"
        ),
    };
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    const auto planned = [&plan](const std::string& name) -> const Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig& {
        const auto it = std::ranges::find_if(plan.physical_printers, [&](const auto& p) { return plan.entries.at(p.entry).name == name; });
        REQUIRE(it != plan.physical_printers.end());
        return it->printer;
    };
    const auto& older = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Older");
    CHECK(older.outcome == Outcome::Imported);
    CHECK(older.reason.find(
              "It was for the printers \"Original Prusa i3 MK3S & MK3S+\" too: a physical printer of PrusaSlicer 3.0 is for one "
              "printer configuration."
          )
          != std::string::npos);
    CHECK(planned("Older").hw_config->template_id == std::optional<std::string>{"mk4s"});
    CHECK(planned("Both").hw_config->template_id == std::optional<std::string>{"mk3s"});
    CHECK(entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "Both").reason.find("It was for") == std::string::npos);
    CHECK(planned("Empty List").hw_config->template_id == std::optional<std::string>{"mk3s"});

    const auto& octoprint = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "OctoPrint");
    CHECK(octoprint.outcome == Outcome::Imported);
    CHECK(octoprint.values.issues.empty());
    CHECK(octoprint.reason.ends_with(
        "Its print host: host_type = octoprint, print_host = 192.168.0.74 (from octoprint_host), printhost_apikey = (set) (from "
        "octoprint_apikey), printhost_cafile = /etc/ssl/certs/octopi.pem (from octoprint_cafile)."
    ));
    const auto& octoprint_upload = std::get<PrinterUpload>(planned("OctoPrint").payload);
    CHECK(planned("OctoPrint").host == "192.168.0.74");
    CHECK(octoprint_upload.api_key == "7E6D5C4B3A29");
    CHECK(octoprint_upload.ca_file == "/etc/ssl/certs/octopi.pem");
    CHECK(report.find("7E6D5C4B3A29") == std::string::npos);

    const auto& both = entry_of(plan.entries, LegacyPresetKind::PhysicalPrinter, "OctoPrint Both");
    CHECK(planned("OctoPrint Both").host == "192.168.0.76");
    const Slic3r::Biz::LegacyImportIssue* alias{find_issue(both, "octoprint_host")};
    REQUIRE(alias != nullptr);
    CHECK(alias->kind == Slic3r::Biz::LegacyImportIssue::Kind::Dropped);
}

TEST_CASE("Only the password of a legacy physical printer is in the password store of the system", "[legacy_preset_import]")
{
    const PresetFolders folders;
    // The password of a Duet is its API key, which PrusaSlicer 2.x keeps in the file.
    const std::vector<LegacyPresetSource> sources{
        mk4s_physical_printer("Duet", "host_type = duet\nprint_host = 192.168.0.95\nprinthost_apikey = stored\nprinthost_password = \n"),
    };
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(sources, folders.load(), system_presets())};
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries));
    const auto& duet = plan.entries.front();
    CHECK(duet.outcome == Outcome::Imported);
    CHECK(duet.values.issues.empty());
    CHECK(duet.reason.ends_with("Its print host: host_type = duet, print_host = 192.168.0.95, printhost_apikey = (set)."));
    REQUIRE(plan.physical_printers.size() == 1);
    const auto& upload = std::get<PrinterUpload>(plan.physical_printers.front().printer.payload);
    CHECK(upload.type == Slic3r::Domain::Duet);
    CHECK(upload.api_key == "stored");
}

TEST_CASE(
    "A legacy single extruder multi-material printer of a model without a multi-material unit is imported with it",
    "[legacy_preset_import]"
)
{
    const PresetFolders folders;
    // "My MK3S" with three extruders and single extruder multi material switched on (#695).
    const LegacyPresetImportPlan plan{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {printer_like(
            "My MK3S.ini",
            "My MK3S MMU",
            {{"nozzle_diameter = 0.4", "nozzle_diameter = 0.4,0.4,0.4"},
             {"nozzle_high_flow = 0", "nozzle_high_flow = 0,0,0"},
             {"printer_technology = FFF",
              "printer_technology = FFF\nsingle_extruder_multi_material = 1"}}
        )},
        folders.load(),
        system_presets()
    )};
    const std::string report{Slic3r::Biz::Preset::format_legacy_preset_import_report(plan.entries)};
    INFO(report);
    const auto& entry = entry_of(plan.entries, LegacyPresetKind::Printer, "My MK3S MMU");
    REQUIRE(entry.outcome == Outcome::Imported);
    const std::string mapping{
        "PrusaSlicer 3.0 loads the printer preset \"My MK3S MMU\" (printer model MK3S, single extruder multi material "
        "with 3 filaments) as Prusa MK3S & MK3S+ MMU3 0.4. It names no multi-material unit, so the newest one for its "
        "printer model is used. If the printer has another multi-material unit, switch the printer to Prusa MK3S & "
        "MK3S+ MMU2S 0.4."
    };
    CHECK(entry.reason.starts_with(mapping));
    CHECK(report.find(mapping) != std::string::npos);
    REQUIRE(plan.printer_configs.size() == 1);
    const auto& hw_config = plan.printer_configs.front().hw_config;
    CHECK(hw_config.name == "My MK3S MMU");
    CHECK(hw_config.material_slot_count() == 5);
    REQUIRE(hw_config.feeders.size() == 1);
    CHECK(hw_config.feeders.begin()->second.model.model == "MMU3");

    // With more extruders than the multi-material unit has slots it is imported as before.
    const LegacyPresetImportPlan six{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {printer_like(
            "My MK3S.ini",
            "My MK3S MMU",
            {{"nozzle_diameter = 0.4", "nozzle_diameter = 0.4,0.4,0.4,0.4,0.4,0.4"},
             {"printer_technology = FFF",
              "printer_technology = FFF\nsingle_extruder_multi_material = 1"}}
        )},
        folders.load(),
        system_presets()
    )};
    const auto& six_entry = entry_of(six.entries, LegacyPresetKind::Printer, "My MK3S MMU");
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(six.entries));
    CHECK(six_entry.reason.find("multi-material unit") == std::string::npos);
    for (const auto& config : six.printer_configs)
        CHECK(config.hw_config.feeders.empty());

    // A tool change by hand (M600) has no multi-material unit: imported without one, as before.
    const LegacyPresetImportPlan m600{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {printer_like(
            "My MK3S.ini",
            "My MK3S MMU",
            {{"nozzle_diameter = 0.4", "nozzle_diameter = 0.4,0.4,0.4"},
             {"nozzle_high_flow = 0", "nozzle_high_flow = 0,0,0"},
             {"printer_technology = FFF",
              "printer_technology = FFF\nsingle_extruder_multi_material = 1\n"
              "toolchange_gcode = G1 E-2 F2400\\nM600\\nG1 E2 F2400"}}
        )},
        folders.load(),
        system_presets()
    )};
    const auto& m600_entry = entry_of(m600.entries, LegacyPresetKind::Printer, "My MK3S MMU");
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(m600.entries));
    CHECK(m600_entry.outcome == Outcome::Imported);
    CHECK(m600_entry.reason.find("multi-material unit") == std::string::npos);
    REQUIRE(m600.printer_configs.size() == 1);
    CHECK(m600.printer_configs.front().hw_config.feeders.empty());
    CHECK(m600.printer_configs.front().hw_config.material_slot_count() == 1);

    // A nozzle no multi-material unit of the model offers (MK3S: 0.8 mm): imported without one, as
    // before.
    const LegacyPresetImportPlan nozzle{Slic3r::Biz::Preset::plan_legacy_preset_import(
        {printer_like(
            "My MK3S.ini",
            "My MK3S MMU",
            {{"nozzle_diameter = 0.4", "nozzle_diameter = 0.8,0.8,0.8"},
             {"nozzle_high_flow = 0", "nozzle_high_flow = 0,0,0"},
             {"printer_technology = FFF",
              "printer_technology = FFF\nsingle_extruder_multi_material = 1"}}
        )},
        folders.load(),
        system_presets()
    )};
    const auto& nozzle_entry = entry_of(nozzle.entries, LegacyPresetKind::Printer, "My MK3S MMU");
    INFO(Slic3r::Biz::Preset::format_legacy_preset_import_report(nozzle.entries));
    CHECK(nozzle_entry.outcome == Outcome::Imported);
    CHECK(nozzle_entry.reason.find("multi-material unit") == std::string::npos);
    REQUIRE(nozzle.printer_configs.size() == 1);
    CHECK(nozzle.printer_configs.front().hw_config.feeders.empty());
    CHECK(nozzle.printer_configs.front().hw_config.material_slot_count() == 1);
}
