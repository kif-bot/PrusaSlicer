#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

// Import of configurations written by PrusaSlicer 2.9.7 (Export Config). The fixtures
// legacy_2_9_7_*.ini were saved by PrusaSlicer 2.9.7 built from the public release tag:
// fff_defaults / sla_defaults with all options at their defaults, mk4s_full / sl1s_full with the
// system presets of the Original Prusa MK4S / SL1S.

namespace Slic3r::Test {

namespace fs = boost::filesystem;

namespace {

class TempIni
{
public:
    explicit TempIni(const std::string& content)
    {
        m_path = fs::temp_directory_path() / fs::unique_path("legacy-%%%%-%%%%.ini");
        boost::nowide::ofstream file(m_path.string(), std::ios::binary);
        file << content;
    }
    ~TempIni()
    {
        boost::system::error_code ec;
        fs::remove(m_path, ec);
    }
    std::string path() const { return m_path.string(); }

private:
    fs::path m_path;
};

std::string fixture_path(const std::string& name)
{
    return (fs::path(TEST_DATA_DIR) / name).string();
}

std::vector<std::string> read_lines(const std::string& name)
{
    boost::nowide::ifstream input(fixture_path(name));
    REQUIRE(bool(input));
    std::vector<std::string> lines;
    for (std::string line; std::getline(input, line);)
        lines.push_back(line);
    return lines;
}

std::string join_lines(const std::vector<std::string>& lines)
{
    std::string result;
    for (const std::string& line : lines)
        result += line + "\n";
    return result;
}

// The fixture with the values of the given keys replaced (or appended when missing).
std::string fixture_with(const std::string& name, const std::map<std::string, std::string>& values)
{
    std::vector<std::string> lines{read_lines(name)};
    std::set<std::string> replaced;
    for (std::string& line : lines) {
        for (const auto& [key, value] : values) {
            if (line.starts_with(key + " =")) {
                line = key + " = " + value;
                replaced.insert(key);
            }
        }
    }
    for (const auto& [key, value] : values)
        if (replaced.count(key) == 0)
            lines.push_back(key + " = " + value);
    return join_lines(lines);
}

const Biz::LegacyImportIssue* find_issue(const Biz::LegacyImportReport& report, const std::string& key)
{
    const auto it = std::ranges::find_if(report.issues, [&key](const Biz::LegacyImportIssue& issue) {
        return issue.key == key;
    });
    return it == report.issues.end() ? nullptr : &*it;
}

std::string describe(const Biz::LegacyImportReport& report)
{
    std::string result;
    for (const Biz::LegacyImportIssue& issue : report.issues)
        result += Biz::to_string(issue.kind) + ": " + issue.key + " = " + issue.original_value + " -> "
            + issue.new_key + " = " + issue.new_value + " (" + issue.reason + ")\n";
    return result;
}

} // namespace

TEST_CASE("Legacy single extruder retraction is imported", "[config][legacy_import]")
{
    // Fork-Issue #572: the per extruder values of a single extruder printer were lost. A single
    // tool print has them in the print settings (it cannot have tool overrides).
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {{"retract_length", "0.77"}, {"max_layer_height", "0.33"}, {"min_layer_height", "0.11"}, {"wipe", "1"}}
    )};
    const Domain::ConfigPack cfg{Biz::load_config_from_legacy_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    REQUIRE(fdm.tool.size() == 1);
    CHECK(fdm.tool.front().overrides.empty());
    CHECK(fdm.print.items.opt("retract_length").get<double>() == Catch::Approx(0.77));
    CHECK(fdm.print.items.opt("max_layer_height").get<double>() == Catch::Approx(0.33));
    CHECK(fdm.print.items.opt("min_layer_height").get<double>() == Catch::Approx(0.11));
    CHECK(fdm.print.items.opt("wipe").get<bool>());
}

TEST_CASE("Legacy first layer infill speed is the solid infill speed", "[config][legacy_import]")
{
    // In 2.x the first layer infill speed applied to the solid infill (the whole first layer).
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"first_layer_infill_speed", "37"}})};
    const Domain::ConfigPack cfg{Biz::load_config_from_legacy_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    CHECK(fdm.print.items.opt("first_layer_solid_infill_speed").get<Domain::FloatOrPercentage>().float_value() == Catch::Approx(37.0));
}

TEST_CASE("Legacy single extruder filament overrides are not enabled", "[config][legacy_import]")
{
    // A filament override of 2.9 is "nil" when not set; it must stay unset.
    const Domain::ConfigPack cfg{Biz::load_config_from_legacy_file(fixture_path("legacy_2_9_7_mk4s_full.ini"))};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    REQUIRE(fdm.filament.size() == 1);
    CHECK_FALSE(fdm.filament.front().overrides.get("retract_length"));
}

TEST_CASE("Legacy invalid value does not abort the import", "[config][legacy_import]")
{
    // Fork-Issue #573: one value that cannot be read made the whole load fail.
    const auto [key, value] = GENERATE(
        std::pair<std::string, std::string>{"perimeters", "three"},
        std::pair<std::string, std::string>{"printhost_authorization_type", ""},
        std::pair<std::string, std::string>{"layer_height", "thin"},
        std::pair<std::string, std::string>{"thumbnails", "16x16/XYZ"}
    );
    CAPTURE(key, value);
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{key, value}})};

    Domain::ConfigPack cfg;
    REQUIRE_NOTHROW(cfg = Biz::load_config_from_legacy_file(ini.path()));
    REQUIRE(std::holds_alternative<Domain::ConfigPackFDM>(cfg));

    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, key)};
    INFO(describe(imported.report));
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(issue->original_value == value);
}

TEST_CASE("Legacy invalid value keeps the default", "[config][legacy_import]")
{
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"perimeters", "three"}, {"layer_height", "0.15"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 3);
    // The other values are imported.
    CHECK(fdm.print.items.opt("layer_height").get<double>() == Catch::Approx(0.15));
}

TEST_CASE("Legacy unknown enum value is reported", "[config][legacy_import]")
{
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"fill_pattern", "hexagonal"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "fill_pattern")};
    INFO(describe(imported.report));
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(issue->original_value == "hexagonal");
}

TEST_CASE("Legacy unknown keys are reported", "[config][legacy_import]")
{
    SECTION("an option of another slicer")
    {
        const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"some_other_slicer_option", "42"}})};
        const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, "some_other_slicer_option")};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Dropped);
        CHECK(issue->original_value == "42");
        CHECK(issue->reason.find("Unknown option") != std::string::npos);
    }
    SECTION("an option removed before PrusaSlicer 2.9")
    {
        const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"pressure_advance", "0.05"}})};
        const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, "pressure_advance")};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Dropped);
        CHECK(issue->reason.find("Removed") != std::string::npos);
    }
    SECTION("an SLA option of PrusaSlicer 2.9.7 with a value")
    {
        const TempIni ini{fixture_with("legacy_2_9_7_sl1s_full.ini", {{"delay_to_reflood", "3,3"}})};
        const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, "delay_to_reflood")};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Dropped);
        CHECK(issue->original_value == "3,3");
    }
    SECTION("a material override PrusaSlicer 3.0 does not have")
    {
        const TempIni ini{fixture_with("legacy_2_9_7_sl1s_full.ini", {{"material_ow_support_critical_angle", "30"}})};
        const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, "material_ow_support_critical_angle")};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Dropped);
        CHECK(issue->reason.find("per material") != std::string::npos);
    }
}

TEST_CASE("Legacy max detour in percent is imported as no limit", "[config][legacy_import]")
{
    // Fork-Issue #107, owner decision: no percent in PrusaSlicer 3.0, 0 (no limit) with a report.
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini", {{"avoid_crossing_perimeters", "1"}, {"avoid_crossing_perimeters_max_detour", "20%"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("avoid_crossing_perimeters_max_detour").get<double>() == 0.0);
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "avoid_crossing_perimeters_max_detour")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Approximated);
    CHECK(issue->original_value == "20%");
    CHECK(issue->new_value == "0");
}

TEST_CASE("Legacy max detour in mm is imported as it is", "[config][legacy_import]")
{
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"avoid_crossing_perimeters_max_detour", "12"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("avoid_crossing_perimeters_max_detour").get<double>() == Catch::Approx(12.0));
    CHECK(find_issue(imported.report, "avoid_crossing_perimeters_max_detour") == nullptr);
}

TEST_CASE("Legacy filament load and unload time become the filament change time", "[config][legacy_import]")
{
    // Fork-Issue #108, owner decision: max(load) + max(unload), with a report.
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini", {{"filament_load_time", "7"}, {"filament_unload_time", "3.5"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(10.5));

    for (const std::string key : {"filament_load_time", "filament_unload_time"}) {
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, key)};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Approximated);
        CHECK(issue->new_key == "filament_change_time");
        CHECK(issue->new_value == "10.5");
    }
}

TEST_CASE("Legacy support material pair is imported as support mode", "[config][legacy_import]")
{
    const auto [support_material, support_material_auto, expected] = GENERATE(
        std::tuple<std::string, std::string, std::string>{"0", "1", "none"},
        std::tuple<std::string, std::string, std::string>{"1", "1", "everywhere"},
        std::tuple<std::string, std::string, std::string>{"1", "0", "enforcers_only"}
    );
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {{"support_material", support_material}, {"support_material_auto", support_material_auto}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("support_material").get<Domain::EnumWrapper>().get_string() == expected);
    CHECK(find_issue(imported.report, "support_material") == nullptr);
    CHECK(find_issue(imported.report, "support_material_auto") == nullptr);
}

TEST_CASE("Legacy post-processing scripts are reported", "[config][legacy_import]")
{
    // E06 D14: post_process is not migrated; the user gets a hint to the plugins.
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"post_process", "/usr/bin/true"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "post_process")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Dropped);
    CHECK(issue->original_value == "/usr/bin/true");
    CHECK(issue->reason.find("plugin") != std::string::npos);
}

TEST_CASE("Legacy print host password is not copied to the report", "[config][legacy_import]")
{
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"printhost_password", "secret"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "printhost_password")};
    REQUIRE(issue != nullptr);
    CHECK(issue->original_value == "(set)");
    CHECK(describe(imported.report).find("secret") == std::string::npos);
}

TEST_CASE("Legacy defaults are imported without issues", "[config][legacy_import]")
{
    // Every key of a 2.9.7 configuration with default values is either imported or dropped with
    // its default value, so nothing is reported.
    const std::string fixture{GENERATE(
        std::string{"legacy_2_9_7_fff_defaults.ini"}, std::string{"legacy_2_9_7_sla_defaults.ini"}
    )};
    CAPTURE(fixture);
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path(fixture))};
    INFO(describe(imported.report));
    CHECK(imported.report.issues.empty());
}

TEST_CASE("Legacy system preset configuration is accounted for", "[config][legacy_import]")
{
    // The configuration of the Prusa system presets: everything the user set is either imported
    // or reported.
    const std::string fixture{GENERATE(
        std::string{"legacy_2_9_7_mk4s_full.ini"}, std::string{"legacy_2_9_7_sl1s_full.ini"}
    )};
    CAPTURE(fixture);
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path(fixture))};
    INFO(describe(imported.report));
    std::set<std::string> reported;
    for (const Biz::LegacyImportIssue& issue : imported.report.issues) {
        CHECK(issue.kind == Biz::LegacyImportIssue::Kind::Dropped);
        reported.insert(issue.key);
    }
    // Options PrusaSlicer 3.0 does not have, set by these system presets.
    const std::set<std::string> expected{
        fixture == "legacy_2_9_7_mk4s_full.ini" ? std::set<std::string>{} : std::set<std::string>{}
    };
    CHECK(reported == expected);
}

TEST_CASE("Legacy import accounts for every key", "[config][legacy_import]")
{
    // Every key read from the file is imported, reported or dropped with its default value.
    const std::string fixture{GENERATE(
        std::string{"legacy_2_9_7_mk4s_full.ini"}, std::string{"legacy_2_9_7_sl1s_full.ini"}
    )};
    CAPTURE(fixture);
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path(fixture))};
    std::set<std::string> accounted{
        imported.report.dropped_default_keys.begin(), imported.report.dropped_default_keys.end()
    };
    for (const Biz::LegacyImportIssue& issue : imported.report.issues)
        accounted.insert(issue.key);
    // A key is never both reported and dropped as default.
    CHECK(accounted.size() == imported.report.issues.size() + imported.report.dropped_default_keys.size());
}

TEST_CASE("Legacy import survives any broken value", "[config][legacy_import]")
{
    // Every value of the configuration replaced by something unreadable: the import completes.
    const std::string fixture{GENERATE(
        std::string{"legacy_2_9_7_mk4s_full.ini"}, std::string{"legacy_2_9_7_sl1s_full.ini"}
    )};
    const std::string broken{GENERATE(std::string{}, std::string{"x?y"}, std::string{"-1e400"}, std::string{"1,"})};
    const std::vector<std::string> lines{read_lines(fixture)};
    for (std::size_t i{1}; i < lines.size(); ++i) {
        const std::size_t separator{lines[i].find(" = ")};
        if (separator == std::string::npos)
            continue;
        const std::string key{lines[i].substr(0, separator)};
        if (key == "printer_technology")
            continue;
        std::vector<std::string> mutated{lines};
        mutated[i] = key + " = " + broken;
        CAPTURE(fixture, key, broken);
        const TempIni ini{join_lines(mutated)};
        CHECK_NOTHROW(Biz::import_legacy_config_file(ini.path()));
    }
}

TEST_CASE("Legacy duplicate key is rejected as by PrusaSlicer 2.9.7", "[config][legacy_import]")
{
    // The INI parser of PrusaSlicer 2.9.7 rejects a file with a duplicate key as well.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_full.ini")};
    lines.push_back("perimeters = 5");
    const TempIni ini{join_lines(lines)};
    CHECK_THROWS(Biz::import_legacy_config_file(ini.path()));
}

TEST_CASE("Legacy import report sample", "[.legacy_import_report]")
{
    // Prints the report of a 2.9.7 MK4S configuration with values PrusaSlicer 3.0 cannot import
    // as they are (for a manual check of the report texts).
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {{"avoid_crossing_perimeters_max_detour", "20%"},
         {"filament_load_time", "7"},
         {"filament_unload_time", "3.5"},
         {"post_process", "/usr/bin/true"},
         {"perimeters", "three"},
         {"fill_pattern", "hexagonal"},
         {"wipe_into_infill", "1"},
         {"some_other_slicer_option", "42"},
         {"printhost_password", "secret"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    std::cout << describe(imported.report);
    std::cout << "dropped with the 2.9.7 default value: " << imported.report.dropped_default_keys.size() << " keys\n";
}

} // namespace Slic3r::Test
