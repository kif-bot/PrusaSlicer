#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <iostream>
#include <iterator>
#include <sstream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/LegacyConfigImport.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/TestUtils/HwConfigUtils.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

// Import of configurations written by PrusaSlicer 2.9.7 (Export Config). The fixtures
// legacy_2_9_7_*.ini were saved by PrusaSlicer 2.9.7 built from the public release tag:
// fff_defaults / sla_defaults with all options at their defaults, mk4s_full / sl1s_full with the
// system presets of the Original Prusa MK4S / SL1S. mk4s_e2e is mk4s_full with non-default values
// of common options. legacy_2_9_7_mk4s.gcode / .bgcode were exported by PrusaSlicer 2.9.7 from
// mk4s_e2e for a 5 mm cube, with a 16x16 thumbnail, as ASCII and binary G-code.

namespace Slic3r::Test {

namespace fs = boost::filesystem;

namespace {

class TempIni
{
public:
    explicit TempIni(const std::string& content, const std::string& extension = ".ini")
    {
        m_path = fs::temp_directory_path() / fs::unique_path("legacy-%%%%-%%%%" + extension);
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

bool looks_numeric(const std::string& value)
{
    static const std::regex number_list{R"(^ *-?[0-9][0-9.e%x+-]*( *, *-?[0-9][0-9.e%x+-]*)* *$)"};
    return std::regex_match(value, number_list);
}

// Text options whose value in the fixtures is a number.
const std::set<std::string>& string_options_with_numbers()
{
    static const std::set<std::string> keys{"printer_variant"};
    return keys;
}

// The keys of an INI file, or of the configuration block of an ASCII G-code file.
std::vector<std::string> keys_of(const std::vector<std::string>& lines)
{
    std::vector<std::string> keys;
    bool gcode{false};
    bool in_block{false};
    for (const std::string& line : lines) {
        if (line == "; prusaslicer_config = begin") {
            gcode    = true;
            in_block = true;
            continue;
        }
        if (line == "; prusaslicer_config = end") {
            in_block = false;
            continue;
        }
        std::string entry{line};
        if (gcode) {
            if (!in_block || !line.starts_with("; "))
                continue;
            entry = line.substr(2);
        } else if (line.starts_with("#") || line.starts_with(";")) {
            continue;
        }
        const std::size_t separator{entry.find(" = ")};
        if (separator != std::string::npos)
            keys.push_back(entry.substr(0, separator));
    }
    return keys;
}

// Every key of the file is imported, reported or dropped with its default value; a key that is
// not imported (reported as not imported or invalid, or dropped) is not imported as well.
void check_accounting(const Biz::LegacyImportReport& report, const std::vector<std::string>& keys)
{
    const std::set<std::string> imported{report.imported_keys.begin(), report.imported_keys.end()};
    std::set<std::string> dropped_default{
        report.dropped_default_keys.begin(), report.dropped_default_keys.end()
    };
    // A key describing a preset is not imported, as a default is not.
    for (const std::string& key : report.preset_keys) {
        CAPTURE(key);
        CHECK(dropped_default.insert(key).second);
    }
    std::set<std::string> reported;
    for (const Biz::LegacyImportIssue& issue : report.issues) {
        reported.insert(issue.key);
        if (issue.kind == Biz::LegacyImportIssue::Kind::Check) {
            CHECK(imported.count(issue.key) == 1);
        } else {
            CAPTURE(issue.key);
            CHECK(imported.count(issue.key) == 0);
        }
    }
    for (const std::string& key : keys) {
        CAPTURE(key);
        CHECK(imported.count(key) + reported.count(key) + dropped_default.count(key) >= 1);
        CHECK(imported.count(key) + dropped_default.count(key) <= 1);
        CHECK(reported.count(key) + dropped_default.count(key) <= 1);
    }
    // Nothing is accounted for that was not in the file.
    const std::set<std::string> file_keys{keys.begin(), keys.end()};
    for (const std::string& key : imported)
        CHECK(file_keys.count(key) == 1);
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

TEST_CASE("Legacy import leaves the solid infill angle to follow the fill angle", "[config][legacy_import]")
{
    // 2.x has no solid infill angle: the fill angle applied to all infill, which a solid infill angle that is not
    // set keeps doing.
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"fill_angle", "30"}})};
    const Domain::ConfigPack cfg{Biz::load_config_from_legacy_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    CHECK(fdm.print.items.opt("fill_angle").get<double>() == Catch::Approx(30.0));
    CHECK_FALSE(fdm.print.items.opt("solid_fill_angle").get<std::optional<int>>().has_value());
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
        std::string{"legacy_2_9_7_mk4s_full.ini"},
        std::string{"legacy_2_9_7_sl1s_full.ini"},
        std::string{"legacy_2_9_7_fff_defaults.ini"},
        std::string{"legacy_2_9_7_sla_defaults.ini"}
    )};
    CAPTURE(fixture);
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path(fixture))};
    const std::vector<std::string> keys{keys_of(read_lines(fixture))};
    REQUIRE(keys.size() > 100);
    check_accounting(imported.report, keys);
    // Most keys are imported as they are.
    CHECK(imported.report.imported_keys.size() > keys.size() / 2);
}

TEST_CASE("Legacy G-code configuration block is imported", "[config][legacy_import]")
{
    const std::string fixture{GENERATE(std::string{"legacy_2_9_7_mk4s.gcode"}, std::string{"legacy_2_9_7_mk4s.bgcode"})};
    CAPTURE(fixture);
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path(fixture))};
    INFO(describe(imported.report));

    // The values of mk4s_e2e that PrusaSlicer 3.0 imports differently, as decided for #8.
    std::set<std::string> reported;
    for (const Biz::LegacyImportIssue& issue : imported.report.issues) {
        CHECK(issue.kind == Biz::LegacyImportIssue::Kind::Approximated);
        reported.insert(issue.key);
    }
    CHECK(reported == std::set<std::string>{"avoid_crossing_perimeters_max_detour", "filament_load_time", "filament_unload_time"});

    // The keys of the ASCII G-code (the binary one has the same configuration, compressed).
    const std::vector<std::string> keys{keys_of(read_lines("legacy_2_9_7_mk4s.gcode"))};
    REQUIRE(keys.size() > 100);
    check_accounting(imported.report, keys);
    CHECK(imported.report.imported_keys.size() > keys.size() / 2);

    CHECK(imported.metadata.printer_model == "MK4S");
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("layer_height").get<double>() == Catch::Approx(0.15));
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 4);
    CHECK(fdm.print.items.opt("retract_length").get<double>() == Catch::Approx(0.77));
    CHECK(fdm.print.items.opt("seam_position").get<Domain::EnumWrapper>().get_string() == "rear");
    CHECK(fdm.print.items.opt("first_layer_solid_infill_speed").get<Domain::FloatOrPercentage>().float_value() == Catch::Approx(37.0));
    CHECK(fdm.print.items.opt("avoid_crossing_perimeters_max_detour").get<double>() == 0.0);
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(10.5));
    REQUIRE(fdm.tool.size() == 1);
    CHECK(fdm.tool.front().overrides.empty());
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
        std::optional<Biz::LegacyConfigImport> imported;
        CHECK_NOTHROW(imported.emplace(Biz::import_legacy_config_file(ini.path())));
        if (!imported)
            continue;
        check_accounting(imported->report, keys_of(mutated));
        // A number that cannot be read is reported, never imported (as 0).
        const std::string original{lines[i].substr(separator + 3)};
        if (broken == "x?y" && looks_numeric(original) && string_options_with_numbers().count(key) == 0) {
            const Biz::LegacyImportIssue* issue{find_issue(imported->report, key)};
            CHECK(issue != nullptr);
        }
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

TEST_CASE("Legacy number list that cannot be read keeps the default", "[config][legacy_import]")
{
    // A list of one number per extruder: before, "x?y" was read as 0 (no retraction).
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"retract_length", "x?y"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "retract_length")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    // The default of PrusaSlicer 2.9.7.
    CHECK(fdm.print.items.opt("retract_length").get<double>() == Catch::Approx(2.0));
}

TEST_CASE("Legacy nil of an option that cannot be nil is reported", "[config][legacy_import]")
{
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"perimeters", "nil"}, {"layer_height", "0.15"}})};
    std::optional<Biz::LegacyConfigImport> imported;
    REQUIRE_NOTHROW(imported.emplace(Biz::import_legacy_config_file(ini.path())));
    const Biz::LegacyImportIssue* issue{find_issue(imported->report, "perimeters")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported->config)};
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 3);
    CHECK(fdm.print.items.opt("layer_height").get<double>() == Catch::Approx(0.15));
}

TEST_CASE("Legacy vertical shell thickness of another slicer is reported", "[config][legacy_import]")
{
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"ensure_vertical_shell_thickness", "enabledd"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "ensure_vertical_shell_thickness")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(issue->new_value == "partial");
}

TEST_CASE("Legacy brim separation follows the elephant foot compensation", "[config][legacy_import]")
{
    // A configuration from before brim_separation: the brim was separated by the elephant foot
    // compensation.
    std::vector<std::string> lines;
    for (const std::string& line : read_lines("legacy_2_9_7_mk4s_full.ini"))
        if (!line.starts_with("brim_separation =") && !line.starts_with("elefant_foot_compensation ="))
            lines.push_back(line);
    lines.push_back("elefant_foot_compensation = 0.2");
    const TempIni ini{join_lines(lines)};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("brim_separation").get<double>() == Catch::Approx(0.2));
}

TEST_CASE("Legacy custom G-code using a removed placeholder is reported", "[config][legacy_import]")
{
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {{"start_gcode", "G28 ; wipe_into_infill\\nM117 {filament_load_time[0]} [filament_unload_time]"},
         {"end_gcode", "M84 ; no placeholder of a removed option: [layer_z] {wipe}"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "start_gcode")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Check);
    CHECK(issue->reason.find("filament_load_time") != std::string::npos);
    CHECK(issue->reason.find("filament_unload_time") != std::string::npos);
    // A name in the G-code around the placeholders is not one.
    CHECK(issue->reason.find("wipe_into_infill") == std::string::npos);
    CHECK(find_issue(imported.report, "end_gcode") == nullptr);
    const std::vector<std::string>& imported_keys{imported.report.imported_keys};
    CHECK(std::ranges::find(imported_keys, "start_gcode") != imported_keys.end());
}

TEST_CASE("Legacy number with extra text is read as by PrusaSlicer 2.9.7 and reported", "[config][legacy_import]")
{
    // PrusaSlicer 2.9.7 read the number at the start of each value and ignored the rest.
    const auto [key, value, read, new_key, new_value] = GENERATE(
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"retract_length", "0.77mm", "0.77", "retract_length", "0.77"},
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"retract_length", "1,", "1", "retract_length", "1"},
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"layer_height", "0.15 mm", "0.15", "layer_height", "0.15"},
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"perimeters", "4.5", "4", "perimeters", "4"},
        // Changed by the migration: the value read, and the option of PrusaSlicer 3.0 holding it.
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"first_layer_infill_speed", "37 mm/s", "37", "first_layer_solid_infill_speed", "37"},
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"brim_width", "0 mm", "0", "brim_type", "no_brim"},
        std::tuple<std::string, std::string, std::string, std::string, std::string>{"brim_width", "-1 mm", "-1", "brim_type", "no_brim"}
    );
    CAPTURE(key, value);
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{key, value}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, key)};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Approximated);
    CHECK(issue->original_value == value);
    CHECK(issue->reason.find("Read as " + read + ",") != std::string::npos);
    CHECK(issue->new_key == new_key);
    CHECK(issue->new_value == new_value);
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    if (key == "brim_width")
        CHECK(fdm.print.items.opt("brim_type").get<Domain::EnumWrapper>().get_string() == "no_brim");
    else if (key == "first_layer_infill_speed")
        CHECK(fdm.print.items.opt("first_layer_solid_infill_speed").get<Domain::FloatOrPercentage>().float_value() == Catch::Approx(37.0));
    else if (key == "perimeters")
        CHECK(fdm.print.items.opt(key).get<int>() == std::stoi(read));
    else
        CHECK(fdm.print.items.opt(key).get<double>() == Catch::Approx(std::stod(read)));
}

TEST_CASE("Legacy brim width of 0 in a 3.0 configuration is reported as the width", "[config][legacy_import]")
{
    // Not migrated (the generator line of PrusaSlicer 3.0, and filament_change_time, new in 3.0):
    // the brim is not turned off.
    std::string content{fixture_with(
        "legacy_2_9_7_mk4s_full.ini", {{"brim_width", "0 mm"}, {"filament_change_time", "12"}}
    )};
    const std::string generator{"# generated by PrusaSlicer 2.9.7 "};
    REQUIRE(content.starts_with(generator));
    content.replace(0, generator.size(), "# generated by PrusaSlicer 3.0.0-alpha1 ");
    const TempIni ini{content};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "brim_width")};
    REQUIRE(issue != nullptr);
    CHECK(issue->new_key == "brim_width");
    CHECK(issue->new_value == "0");
}

TEST_CASE("Legacy brim width with extra text is reported as the width", "[config][legacy_import]")
{
    // Only a width of 0 is turned into brim_type = no_brim by the migration.
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"brim_type", "no_brim"}, {"brim_width", "3 mm"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "brim_width")};
    REQUIRE(issue != nullptr);
    CHECK(issue->new_key == "brim_width");
    CHECK(issue->new_value == "3");
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("brim_width").get<double>() == Catch::Approx(3.0));
}

TEST_CASE("Legacy number with extra text is reported for its own key only", "[config][legacy_import]")
{
    // An older spelling of the same option, written exactly, is not a number with extra text.
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini", {{"first_layer_height", "0.2 mm"}, {"first_layer_height_ratio", "0.5"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* inexact{find_issue(imported.report, "first_layer_height")};
    REQUIRE(inexact != nullptr);
    CHECK(inexact->reason.find("Not a number") != std::string::npos);
    for (const Biz::LegacyImportIssue& issue : imported.report.issues) {
        CAPTURE(issue.key);
        CHECK((issue.key == "first_layer_height" || issue.reason.find("Not a number") == std::string::npos));
    }
}

TEST_CASE("Legacy removed placeholder in the legacy index syntax is reported", "[config][legacy_import]")
{
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {{"start_gcode", "M117 [filament_load_time_0]"},
         {"end_gcode", "M117 {\"filament_load_time\"} [layer_num]"},
         // A local variable, not the legacy index syntax.
         {"before_layer_gcode", "{local filament_load_time_0 = 5}M117 {filament_load_time_0}"},
         // A brace in a regex literal does not hide the legacy syntax after it.
         {"toolchange_gcode", "{if printer_notes =~ /.*[{].*/}M117 [filament_load_time_0]{endif}"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "start_gcode")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Check);
    CHECK(issue->reason.find("filament_load_time") != std::string::npos);
    // A string literal and a local variable are not placeholders.
    CHECK(find_issue(imported.report, "end_gcode") == nullptr);
    CHECK(find_issue(imported.report, "before_layer_gcode") == nullptr);
    const Biz::LegacyImportIssue* toolchange{find_issue(imported.report, "toolchange_gcode")};
    REQUIRE(toolchange != nullptr);
    CHECK(toolchange->reason.find("filament_load_time") != std::string::npos);
}

TEST_CASE("Legacy preset descriptions are not imported", "[config][legacy_import]")
{
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path("legacy_2_9_7_mk4s_full.ini"))};
    const std::vector<std::string>& preset_keys{imported.report.preset_keys};
    const std::vector<std::string>& imported_keys{imported.report.imported_keys};
    for (const std::string key : {"compatible_printers_condition", "default_filament_profile", "default_print_profile"}) {
        CAPTURE(key);
        CHECK(std::ranges::find(preset_keys, key) != preset_keys.end());
        CHECK(std::ranges::find(imported_keys, key) == imported_keys.end());
    }
    // The keys kept in the preset metadata are imported.
    CHECK(std::ranges::find(imported_keys, "printer_model") != imported_keys.end());
    CHECK(imported.metadata.printer_model == "MK4S");
}

TEST_CASE("Legacy invalid brim separation keeps the default", "[config][legacy_import]")
{
    // Only a missing brim separation follows the elephant foot compensation.
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini", {{"brim_separation", "thin"}, {"elefant_foot_compensation", "0.2"}}
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "brim_separation")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("brim_separation").get<double>() == 0.0);
}

TEST_CASE("Configuration block keeps the print value of a tool without an override", "[config][legacy_import]")
{
    Domain::ConfigPack config{Biz::load_config_from_legacy_file(fixture_path("legacy_2_9_7_mk4s_full.ini"))};
    auto& fdm{std::get<Domain::ConfigPackFDM>(config)};
    fdm.tool.push_back(fdm.tool.front());
    fdm.filament.push_back(fdm.filament.front());
    fdm.print.items.opt("retract_length").set(0.7);
    fdm.tool.front().overrides.set("retract_length", 1.2);
    const std::string block{Biz::serialize_as_legacy_config(config, Test::create_dummy_hw_config(2, 0.4))};
    CHECK(block.find("\nretract_length = 1.2,0.7\n") != std::string::npos);
}

TEST_CASE("Configuration block of PrusaSlicer 3.0 G-code is not migrated from 2.x", "[config][legacy_import]")
{
    // PrusaSlicer 3.0 writes its configuration in the 2.x format into the G-code.
    Domain::ConfigPack config{Biz::load_config_from_legacy_file(fixture_path("legacy_2_9_7_mk4s_full.ini"))};
    auto& fdm{std::get<Domain::ConfigPackFDM>(config)};
    fdm.printer.items.opt("filament_change_time").set(12.0);
    fdm.print.items.opt("first_layer_infill_speed").set(Domain::FloatOrPercentage{20.0});
    fdm.print.items.opt("first_layer_solid_infill_speed").set(Domain::FloatOrPercentage{30.0});
    const std::string block{Biz::serialize_as_legacy_config(config, Test::create_dummy_hw_config(1, 0.4))};

    // Told apart by the version, or, when the generator line is not the first line (a
    // post-processing script added a line before it), by the keys PrusaSlicer 2.x did not have (a
    // generator line of 2.x decides for 2.x, Fork-Issue #774).
    std::string gcode{GENERATE(std::string{}, std::string{"; post-processed\n"})};
    gcode += "; generated by PrusaSlicer 3.0.0-alpha1 on 2026-12-01 at 10:00:00 UTC\n";
    CAPTURE(gcode);
    gcode += "G28\n\n; prusaslicer_config = begin\n";
    std::istringstream lines{block};
    for (std::string line; std::getline(lines, line);)
        if (!line.empty())
            gcode += (line.starts_with(";") ? "" : "; ") + line + "\n";
    gcode += "; prusaslicer_config = end\n";

    const boost::filesystem::path path{
        fs::temp_directory_path() / fs::unique_path("legacy-%%%%-%%%%.gcode")
    };
    {
        boost::nowide::ofstream file(path.string(), std::ios::binary);
        file << gcode;
    }
    const Domain::ConfigPack loaded{Biz::load_config_from_legacy_file(path.string())};
    boost::system::error_code ec;
    fs::remove(path, ec);
    const auto& loaded_fdm{std::get<Domain::ConfigPackFDM>(loaded)};
    CHECK(loaded_fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(12.0));
    CHECK(loaded_fdm.print.items.opt("first_layer_infill_speed").get<Domain::FloatOrPercentage>().float_value() == Catch::Approx(20.0));
    CHECK(loaded_fdm.print.items.opt("first_layer_solid_infill_speed").get<Domain::FloatOrPercentage>().float_value() == Catch::Approx(30.0));
}

TEST_CASE("Legacy single extruder configuration survives the configuration block of G-code", "[config][legacy_import]")
{
    // PrusaSlicer 3.0 writes its configuration in the 2.x format into the G-code. The values that
    // PrusaSlicer 2.x has once per extruder are print values of a single extruder printer.
    const std::string fixture{GENERATE(std::string{"legacy_2_9_7_mk4s_full.ini"}, std::string{"legacy_2_9_7_mk4s_e2e.ini"})};
    CAPTURE(fixture);
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(fixture_path(fixture))};
    const std::string block{Biz::serialize_as_legacy_config(imported.config, Test::create_dummy_hw_config(1, 0.4))};

    std::map<std::string, std::string> written;
    std::istringstream lines{block};
    for (std::string line; std::getline(lines, line);)
        if (const std::size_t separator{line.find(" = ")}; separator != std::string::npos)
            written[line.substr(0, separator)] = line.substr(separator + 3);

    // Imported with an equal meaning in PrusaSlicer 3.0, so written differently.
    static const std::set<std::string> converted{
        // A brim width of 0 is brim_type = no_brim.
        "brim_type", "brim_width",
        // The pair support_material, support_material_auto is one support mode.
        "support_material",
        // The 2.x first layer infill speed is the solid infill speed.
        "first_layer_infill_speed",
        // An extrusion width in percent of the layer height is in mm.
        "first_layer_extrusion_width",
        // The names of the presets are not part of the configuration.
        "default_filament_profile", "default_print_profile",
    };
    std::map<std::string, std::string> issue_keys;
    for (const Biz::LegacyImportIssue& issue : imported.report.issues)
        issue_keys[issue.key] = issue.new_key;
    std::vector<std::string> differences;
    for (const std::string& line : read_lines(fixture)) {
        const std::size_t separator{line.find(" = ")};
        if (line.starts_with("#") || separator == std::string::npos)
            continue;
        const std::string key{line.substr(0, separator)};
        const auto value = written.find(key);
        // Not imported as it was (reported), or not in the configuration of PrusaSlicer 3.0.
        if (issue_keys.count(key) > 0 || value == written.end() || converted.count(key) > 0)
            continue;
        if (value->second != line.substr(separator + 3))
            differences.push_back(key + ": " + line.substr(separator + 3) + " -> " + value->second);
    }
    INFO(join_lines(differences));
    CHECK(written.at("retract_length") == (fixture == "legacy_2_9_7_mk4s_e2e.ini" ? "0.77" : "0.7"));
    CHECK(differences.empty());
}

TEST_CASE("Legacy configurations loaded together are one configuration", "[config][legacy_import]")
{
    // As --load of PrusaSlicer 2.x: a printer configuration and a print configuration.
    const TempIni print{"layer_height = 0.1\nperimeters = 5\nseam_position = rear\n"};
    const Biz::LegacyConfigImport imported{
        Biz::import_legacy_config_files({fixture_path("legacy_2_9_7_mk4s_full.ini"), print.path()})
    };
    INFO(describe(imported.report));
    CHECK(imported.report.issues.empty());
    CHECK(imported.metadata.printer_model == "MK4S");
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    // The later file replaces the values of the earlier one, the rest is kept.
    CHECK(fdm.print.items.opt("layer_height").get<double>() == Catch::Approx(0.1));
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 5);
    CHECK(fdm.print.items.opt("seam_position").get<Domain::EnumWrapper>().get_string() == "rear");
    CHECK(fdm.print.items.opt("retract_length").get<double>() == Catch::Approx(0.7));
}

TEST_CASE("Legacy value replaced by a later file is not reported", "[config][legacy_import]")
{
    const TempIni first{fixture_with(
        "legacy_2_9_7_mk4s_full.ini", {{"perimeters", "three"}, {"fill_pattern", "hexagonal"}}
    )};
    const TempIni second{"perimeters = 4\nfill_pattern = gyroid\n"};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_files({first.path(), second.path()})};
    INFO(describe(imported.report));
    CHECK(find_issue(imported.report, "perimeters") == nullptr);
    CHECK(find_issue(imported.report, "fill_pattern") == nullptr);
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 4);
    CHECK(fdm.print.items.opt("fill_pattern").get<Domain::EnumWrapper>().get_string() == "gyroid");
}

TEST_CASE("Legacy value broken by a later file is reported", "[config][legacy_import]")
{
    const TempIni second{"perimeters = three\nfill_pattern = hexagonal\n"};
    const Biz::LegacyConfigImport imported{
        Biz::import_legacy_config_files({fixture_path("legacy_2_9_7_mk4s_full.ini"), second.path()})
    };
    INFO(describe(imported.report));
    const Biz::LegacyImportIssue* perimeters{find_issue(imported.report, "perimeters")};
    REQUIRE(perimeters != nullptr);
    CHECK(perimeters->kind == Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(perimeters->original_value == "three");
    const Biz::LegacyImportIssue* fill_pattern{find_issue(imported.report, "fill_pattern")};
    REQUIRE(fill_pattern != nullptr);
    CHECK(fill_pattern->original_value == "hexagonal");
}

TEST_CASE("Legacy thumbnails replaced by a later file are not reported", "[config][legacy_import]")
{
    const TempIni first{fixture_with("legacy_2_9_7_mk4s_full.ini", {{"thumbnails", "16x16/XYZ"}})};
    const TempIni second{"thumbnails = 32x32/PNG\n"};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_files({first.path(), second.path()})};
    INFO(describe(imported.report));
    CHECK(find_issue(imported.report, "thumbnails") == nullptr);
    const std::vector<std::string>& imported_keys{imported.report.imported_keys};
    CHECK(std::ranges::find(imported_keys, "thumbnails") != imported_keys.end());
}

TEST_CASE("Legacy configurations of different printer technologies are not loaded together", "[config][legacy_import]")
{
    // As PrusaSlicer 2.9.7. A file without a printer technology is loaded with any.
    CHECK_THROWS(Biz::import_legacy_config_files(
        {fixture_path("legacy_2_9_7_sl1s_full.ini"), fixture_path("legacy_2_9_7_mk4s_full.ini")}
    ));
    const TempIni print{"layer_height = 0.1\n"};
    CHECK_NOTHROW(Biz::import_legacy_config_files({fixture_path("legacy_2_9_7_mk4s_full.ini"), print.path()}));
    // The technology as parsed: an unknown spelling is FFF, as in PrusaSlicer 2.9.7.
    const TempIni lowercase{"printer_technology = fff\nlayer_height = 0.1\n"};
    CHECK_NOTHROW(Biz::import_legacy_config_files({lowercase.path(), fixture_path("legacy_2_9_7_mk4s_full.ini")}));
}

TEST_CASE("Legacy configurations of PrusaSlicer 2.x and 3.0 are not loaded together", "[config][legacy_import]")
{
    // filament_change_time is new in PrusaSlicer 3.0: the file is not migrated from 2.x.
    const TempIni written_by_3_0{"filament_change_time = 12\n"};
    CHECK_THROWS(Biz::import_legacy_config_files({written_by_3_0.path(), fixture_path("legacy_2_9_7_mk4s_full.ini")}));
    CHECK_THROWS(Biz::import_legacy_config_files({fixture_path("legacy_2_9_7_mk4s_full.ini"), written_by_3_0.path()}));
}

TEST_CASE(
    "Legacy configuration of PrusaSlicer 2.x marked as written by PrusaSlicer 3.0 is refused",
    "[config][legacy_import]"
)
{
    // Fork-Issue #738: the generator line names PrusaSlicer 3.0, the keys are of PrusaSlicer 2.x.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    REQUIRE(lines.front().starts_with("# generated by PrusaSlicer 2.9.7 "));
    lines.front() = "# generated by PrusaSlicer 3.0.0-alpha1 on 2026-12-07 at 05:53:14 UTC";
    const TempIni marked_3_0{join_lines(lines)};
    std::string message;
    try {
        Biz::import_legacy_config_file(marked_3_0.path());
    } catch (const std::runtime_error& error) {
        message = error.what();
    }
    CHECK(message.find("PrusaSlicer 3.0.0-alpha1 wrote it") != std::string::npos);
    CHECK(message.find("its options are those of PrusaSlicer 2.x") != std::string::npos);
    // File > Import > Import Config refuses it as written by PrusaSlicer 3.0, as before.
    CHECK_THROWS_AS(
        Biz::import_legacy_config_files({marked_3_0.path()}, Biz::LegacyConfigWriters::Only2x),
        Biz::LegacyConfigWrittenBy3_0
    );
    // Also among other configurations.
    CHECK_THROWS(
        Biz::import_legacy_config_files(
            {fixture_path("legacy_2_9_7_mk4s_full.ini"), marked_3_0.path()}
        )
    );
}

TEST_CASE(
    "Configuration block of PrusaSlicer 3.0 has the keys PrusaSlicer 2.x did not have",
    "[config][legacy_import]"
)
{
    // A configuration whose generator line names PrusaSlicer 3.0 without any of them is refused.
    const Domain::ConfigPack config{
        Biz::load_config_from_legacy_file(fixture_path("legacy_2_9_7_mk4s_full.ini"))
    };
    const std::string block{
        Biz::serialize_as_legacy_config(config, Test::create_dummy_hw_config(1, 0.4))
    };
    for (const std::string key :
         {"enable_pressure_advance_during_ramming",
          "filament_change_time",
          "filament_ramming_initial_delay",
          "filament_ramming_temperature_delta",
          "first_layer_solid_infill_speed",
          "stuck_filament_detection"})
    {
        CAPTURE(key);
        CHECK(block.find("\n" + key + " = ") != std::string::npos);
    }
}

TEST_CASE(
    "Legacy configuration of PrusaSlicer 2.x with a key new in PrusaSlicer 3.0 is migrated from 2.x",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: the generator line of PrusaSlicer 2.x decides. The configuration is migrated
    // from 2.x (filament_change_time from the load and unload times, the 2.x first layer infill
    // speed moved), the key of 3.0 keeps its value, and the report says so.
    const std::string content{
        fixture_with("legacy_2_9_7_mk4s_e2e.ini", {{"first_layer_solid_infill_speed", "30"}})
    };
    REQUIRE(content.starts_with("# generated by PrusaSlicer 2.9.7 "));
    const TempIni ini{content};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(10.5));
    CHECK(
        fdm.print.items.opt("first_layer_solid_infill_speed")
            .get<Domain::FloatOrPercentage>()
            .float_value()
        == Catch::Approx(30.0)
    );
    // The 2.x first layer infill speed (37) went to first_layer_solid_infill_speed, which the file
    // sets: it is not used, and reported.
    CHECK(
        fdm.print.items.opt("first_layer_infill_speed")
            .get<Domain::FloatOrPercentage>()
            .float_value()
        == Catch::Approx(0.0)
    );
    const Biz::LegacyImportIssue* infill{find_issue(imported.report, "first_layer_infill_speed")};
    REQUIRE(infill != nullptr);
    CHECK(infill->kind == Biz::LegacyImportIssue::Kind::Dropped);
    CHECK(infill->original_value == "37");

    const Biz::LegacyImportIssue* key_of_3_0{
        find_issue(imported.report, "first_layer_solid_infill_speed")
    };
    REQUIRE(key_of_3_0 != nullptr);
    CHECK(key_of_3_0->kind == Biz::LegacyImportIssue::Kind::Check);
    CHECK(key_of_3_0->new_key == "first_layer_solid_infill_speed");
    CHECK(key_of_3_0->new_value == "30");
    CHECK(key_of_3_0->reason.find("first line that PrusaSlicer 2.x wrote it") != std::string::npos);
    CHECK(key_of_3_0->reason.find("PrusaSlicer 2.x did not have this option") != std::string::npos);
    for (const std::string key : {"filament_load_time", "filament_unload_time"}) {
        CAPTURE(key);
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, key)};
        REQUIRE(issue != nullptr);
        CHECK(issue->new_key == "filament_change_time");
        CHECK(issue->new_value == "10.5");
        CHECK(
            issue->reason.find("the longest load time plus the longest unload time")
            != std::string::npos
        );
    }

    // File > Import > Import Config imports it, and the importer of 2.x presets takes it as 2.x.
    CHECK_NOTHROW(Biz::import_legacy_config_files({ini.path()}, Biz::LegacyConfigWriters::Only2x));
    CHECK_FALSE(Biz::is_written_by_prusaslicer_3(content));

    // Loaded together with other configurations of 2.x, not with one of 3.0.
    CHECK_NOTHROW(
        Biz::import_legacy_config_files({fixture_path("legacy_2_9_7_mk4s_full.ini"), ini.path()})
    );
    const TempIni written_by_3_0{"filament_change_time = 12\n"};
    CHECK_THROWS_WITH(
        Biz::import_legacy_config_files({ini.path(), written_by_3_0.path()}),
        Catch::Matchers::ContainsSubstring("cannot be loaded together")
    );
}

TEST_CASE(
    "Legacy configuration without a generator line and with a key new in PrusaSlicer 3.0 is of 3.0",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: without a generator line, a key PrusaSlicer 2.x did not have decides, as
    // before. Not migrated from 2.x: no filament_change_time from the load and unload times.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    REQUIRE(lines.front().starts_with("# generated by PrusaSlicer 2.9.7 "));
    lines.erase(lines.begin());
    lines.push_back("first_layer_solid_infill_speed = 30");
    const std::string content{join_lines(lines)};
    const TempIni ini{content};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    const Domain::ConfigPackFDM defaults;
    CHECK(
        fdm.printer.items.opt("filament_change_time").get<double>()
        == Catch::Approx(defaults.printer.items.opt("filament_change_time").get<double>())
    );
    CHECK(find_issue(imported.report, "first_layer_solid_infill_speed") == nullptr);
    CHECK_THROWS_AS(
        Biz::import_legacy_config_files({ini.path()}, Biz::LegacyConfigWriters::Only2x),
        Biz::LegacyConfigWrittenBy3_0
    );
    CHECK(Biz::is_written_by_prusaslicer_3(content));
}

TEST_CASE(
    "Legacy configuration of PrusaSlicer 2.x keeps the values of its keys new in PrusaSlicer 3.0",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: the migration from 2.x derives these options; the values of the file win.
    // RAMMING_EXTRA makes the migration set the ramming options, a brim width of 0 turns the brim
    // off (a migration of 2.x only).
    const TempIni ini{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {
            {"printer_notes", "PRINTER_MODEL_MK4S\\nRAMMING_EXTRA"},
            {"filament_load_time", "7"},
            {"filament_unload_time", "3.5"},
            {"filament_change_time", "5"},
            {"enable_pressure_advance_during_ramming", "0"},
            {"filament_ramming_initial_delay", "0.5"},
            {"filament_ramming_temperature_delta", "-5"},
            {"stuck_filament_detection", "0"},
        }
    )};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("brim_type").get<Domain::EnumWrapper>().get_string() == "no_brim");
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(5.0));

    const std::string block{
        Biz::serialize_as_legacy_config(imported.config, Test::create_dummy_hw_config(1, 0.4))
    };
    for (const auto& [key, value] : std::vector<std::pair<std::string, std::string>>{
             {"filament_change_time", "5"},
             {"enable_pressure_advance_during_ramming", "0"},
             {"filament_ramming_initial_delay", "0.5"},
             {"filament_ramming_temperature_delta", "-5"},
             {"stuck_filament_detection", "0"},
         })
    {
        CAPTURE(key);
        CHECK(block.find("\n" + key + " = " + value + "\n") != std::string::npos);
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, key)};
        REQUIRE(issue != nullptr);
        CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Check);
        CHECK(issue->new_value == value);
    }
    for (const std::string key : {"filament_load_time", "filament_unload_time"}) {
        CAPTURE(key);
        const Biz::LegacyImportIssue* issue{find_issue(imported.report, key)};
        REQUIRE(issue != nullptr);
        CHECK(issue->new_value == "5");
        CHECK(issue->reason.find("the configuration sets it") != std::string::npos);
    }

    // Without them, the migration derives them.
    const TempIni derived{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {
            {"printer_notes", "PRINTER_MODEL_MK4S\\nRAMMING_EXTRA"},
            {"filament_load_time", "7"},
            {"filament_unload_time", "3.5"},
        }
    )};
    const std::string derived_block{Biz::serialize_as_legacy_config(
        Biz::import_legacy_config_file(derived.path()).config,
        Test::create_dummy_hw_config(1, 0.4)
    )};
    for (const std::string line :
         {"filament_change_time = 10.5", "enable_pressure_advance_during_ramming = 1",
          "filament_ramming_initial_delay = 1.5", "filament_ramming_temperature_delta = -20",
          "stuck_filament_detection = 1"})
    {
        CAPTURE(line);
        CHECK(derived_block.find("\n" + std::string{line} + "\n") != std::string::npos);
    }
}

TEST_CASE(
    "Legacy configuration of PrusaSlicer 2.x with an unreadable key new in PrusaSlicer 3.0",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: the value the migration derives is used, and the report names it.
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_e2e.ini", {{"filament_change_time", "abc"}})};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(10.5));
    const Biz::LegacyImportIssue* issue{find_issue(imported.report, "filament_change_time")};
    REQUIRE(issue != nullptr);
    CHECK(issue->kind == Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(issue->new_key == "filament_change_time");
    CHECK(issue->new_value == "10.5");
    CHECK(issue->reason.find("derived from the options of PrusaSlicer 2.x") != std::string::npos);

    // Not derived without RAMMING_EXTRA: the default is used.
    const TempIni ramming{
        fixture_with("legacy_2_9_7_mk4s_e2e.ini", {{"filament_ramming_initial_delay", "abc"}})
    };
    const Biz::LegacyConfigImport ramming_imported{Biz::import_legacy_config_file(ramming.path())};
    INFO(describe(ramming_imported.report));
    const Biz::LegacyImportIssue* delay{
        find_issue(ramming_imported.report, "filament_ramming_initial_delay")
    };
    REQUIRE(delay != nullptr);
    CHECK(delay->kind == Biz::LegacyImportIssue::Kind::Invalid);
    CHECK(delay->reason == "The value cannot be read, the default is used.");
}

TEST_CASE(
    "Legacy configuration of PrusaSlicer 2.x keeps a key new in PrusaSlicer 3.0 as it was read",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: a percent, and a number with extra text (reported as such).
    const TempIni percent{
        fixture_with("legacy_2_9_7_mk4s_e2e.ini", {{"first_layer_solid_infill_speed", "50%"}})
    };
    const Biz::LegacyConfigImport percent_imported{Biz::import_legacy_config_file(percent.path())};
    INFO(describe(percent_imported.report));
    const std::string block{Biz::serialize_as_legacy_config(
        percent_imported.config, Test::create_dummy_hw_config(1, 0.4)
    )};
    CHECK(block.find("\nfirst_layer_solid_infill_speed = 50%\n") != std::string::npos);
    const Biz::LegacyImportIssue* kept{
        find_issue(percent_imported.report, "first_layer_solid_infill_speed")
    };
    REQUIRE(kept != nullptr);
    CHECK(kept->kind == Biz::LegacyImportIssue::Kind::Check);
    CHECK(kept->new_value == "50%");

    const TempIni inexact{
        fixture_with("legacy_2_9_7_mk4s_e2e.ini", {{"filament_change_time", "5 s"}})
    };
    const Biz::LegacyConfigImport inexact_imported{Biz::import_legacy_config_file(inexact.path())};
    INFO(describe(inexact_imported.report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(inexact_imported.config)};
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(5.0));
    const Biz::LegacyImportIssue* change_time{
        find_issue(inexact_imported.report, "filament_change_time")
    };
    REQUIRE(change_time != nullptr);
    CHECK(change_time->kind == Biz::LegacyImportIssue::Kind::Check);
    CHECK(change_time->reason.find("this value is kept") != std::string::npos);
    CHECK(
        change_time->reason.find("Not a number as written by PrusaSlicer 2.x. Read as 5.")
        != std::string::npos
    );
}

TEST_CASE(
    "Legacy configuration of an XL of PrusaSlicer 2.x keeps its keys new in PrusaSlicer 3.0",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: the migration derives 4.5 s and the stuck filament detection for the XL.
    const std::string xl_notes{"PRINTER_VENDOR_PRUSA3D\\nPRINTER_MODEL_XL"};
    const TempIni kept{fixture_with(
        "legacy_2_9_7_mk4s_full.ini",
        {{"printer_notes", xl_notes},
         {"filament_change_time", "6"},
         {"stuck_filament_detection", "0"}}
    )};
    const TempIni derived{
        fixture_with("legacy_2_9_7_mk4s_full.ini", {{"printer_notes", xl_notes}})
    };
    const auto block_of = [](const TempIni& ini) {
        return Biz::serialize_as_legacy_config(
            Biz::import_legacy_config_file(ini.path()).config, Test::create_dummy_hw_config(1, 0.4)
        );
    };
    const std::string kept_block{block_of(kept)};
    CHECK(kept_block.find("\nfilament_change_time = 6\n") != std::string::npos);
    CHECK(kept_block.find("\nstuck_filament_detection = 0\n") != std::string::npos);
    const std::string derived_block{block_of(derived)};
    CHECK(derived_block.find("\nfilament_change_time = 4.5\n") != std::string::npos);
    CHECK(derived_block.find("\nstuck_filament_detection = 1\n") != std::string::npos);
}

TEST_CASE(
    "Legacy G-code of PrusaSlicer 2.x with a key new in PrusaSlicer 3.0 is migrated from 2.x",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: the configuration block of a G-code, as File > Import > Import Config loads
    // it.
    std::string gcode{"; generated by PrusaSlicer 2.9.7 on 2026-12-01 at 10:00:00 UTC\n"};
    gcode += "G28\n\n; prusaslicer_config = begin\n";
    for (const std::string& line : read_lines("legacy_2_9_7_mk4s_e2e.ini"))
        if (!line.empty() && !line.starts_with("#"))
            gcode += "; " + line + "\n";
    gcode += "; first_layer_solid_infill_speed = 30\n; prusaslicer_config = end\n";
    const TempIni file{gcode, ".gcode"};
    std::optional<Biz::LegacyConfigImport> imported;
    REQUIRE_NOTHROW(
        imported.emplace(
            Biz::import_legacy_config_files({file.path()}, Biz::LegacyConfigWriters::Only2x)
        )
    );
    INFO(describe(imported->report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported->config)};
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(10.5));
    CHECK(
        fdm.print.items.opt("first_layer_solid_infill_speed")
            .get<Domain::FloatOrPercentage>()
            .float_value()
        == Catch::Approx(30.0)
    );
    const Biz::LegacyImportIssue* kept{
        find_issue(imported->report, "first_layer_solid_infill_speed")
    };
    REQUIRE(kept != nullptr);
    CHECK(kept->kind == Biz::LegacyImportIssue::Kind::Check);
}

TEST_CASE(
    "Legacy configuration without a version of PrusaSlicer in its first line is told apart by keys",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: a first line that is not a generator line of PrusaSlicer with a version
    // (another slicer, or no version) is no generator line: a key new in 3.0 decides, as before.
    const std::string first_line{GENERATE(
        std::string{"# generated by PrusaSlicer on 2026-01-01 at 12:00:00 UTC"},
        std::string{"# generated by SuperSlicer 2.5.59 on 2026-01-01 at 12:00:00 UTC"}
    )};
    CAPTURE(first_line);
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    REQUIRE(lines.front().starts_with("# generated by PrusaSlicer 2.9.7 "));
    lines.front() = first_line;
    lines.push_back("first_layer_solid_infill_speed = 30");
    const std::string content{join_lines(lines)};
    const TempIni ini{content};
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    const Domain::ConfigPackFDM defaults;
    CHECK(
        fdm.printer.items.opt("filament_change_time").get<double>()
        == Catch::Approx(defaults.printer.items.opt("filament_change_time").get<double>())
    );
    CHECK_THROWS_AS(
        Biz::import_legacy_config_files({ini.path()}, Biz::LegacyConfigWriters::Only2x),
        Biz::LegacyConfigWrittenBy3_0
    );
    CHECK(Biz::is_written_by_prusaslicer_3(content));
}

TEST_CASE(
    "Legacy configuration of PrusaSlicer 2.x with a key new in PrusaSlicer 3.0 reports no default",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: a 2.x first_layer_infill_speed of the default (0) is not reported as
    // dropped next to the first_layer_solid_infill_speed of the file.
    const TempIni ini{
        fixture_with("legacy_2_9_7_mk4s_full.ini", {{"first_layer_solid_infill_speed", "30"}})
    };
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_file(ini.path())};
    INFO(describe(imported.report));
    CHECK(find_issue(imported.report, "first_layer_infill_speed") == nullptr);
    REQUIRE(find_issue(imported.report, "first_layer_solid_infill_speed") != nullptr);

    // An SLA configuration does not keep the options of FFF printers new in 3.0.
    const TempIni sla{fixture_with("legacy_2_9_7_sl1s_full.ini", {{"filament_change_time", "5"}})};
    const Biz::LegacyConfigImport sla_imported{Biz::import_legacy_config_file(sla.path())};
    INFO(describe(sla_imported.report));
    const Biz::LegacyImportIssue* change_time{
        find_issue(sla_imported.report, "filament_change_time")
    };
    CHECK((change_time == nullptr || change_time->kind != Biz::LegacyImportIssue::Kind::Check));
}

TEST_CASE("Legacy configuration is told apart from the JSON configuration", "[config][legacy_import]")
{
    CHECK(Biz::is_legacy_config_file(fixture_path("legacy_2_9_7_mk4s_full.ini")));
    const TempIni json{"\xEF\xBB\xBF \n {\"printer\": {}}"};
    CHECK_FALSE(Biz::is_legacy_config_file(json.path()));
    const TempIni empty{""};
    CHECK(Biz::is_legacy_config_file(empty.path()));
    CHECK_THROWS(Biz::is_legacy_config_file((fs::temp_directory_path() / fs::unique_path("missing-%%%%-%%%%.ini")).string()));
}

namespace {

// A 3MF project with the given files, removed at the end.
class Temp3mf
{
public:
    explicit Temp3mf(const std::vector<std::pair<std::string, std::string>>& files)
    {
        m_path = fs::temp_directory_path() / fs::unique_path("legacy-%%%%-%%%%.3mf");
        Biz::Algorithms::ZipArchive archive{Biz::Algorithms::ZipArchive::open(
            m_path.string(),
            Biz::Algorithms::ZipArchive::Mode::Write
        )};
        REQUIRE(archive.is_open());
        for (const auto& [name, content] : files)
            REQUIRE(archive.add_entry(name, content.data(), content.size()));
        REQUIRE(archive.close());
    }

    ~Temp3mf()
    {
        boost::system::error_code ec;
        fs::remove(m_path, ec);
    }

    std::string path() const
    {
        return m_path.string();
    }

private:
    fs::path m_path;
};

// The configuration of a 3MF project of PrusaSlicer 2.9.7 (Metadata/Slic3r_PE.config) with the
// keys of an INI written by Export Config: its lines as G-code comments after the generator line.
std::string project_config_of(const std::vector<std::string>& ini_lines)
{
    std::string config{"; generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC\n\n"};
    for (const std::string& line : ini_lines)
        if (!line.empty() && line.front() != '#')
            config += "; " + line + "\n";
    return config;
}

const std::string MODEL{
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<model unit=\"millimeter\"/>\n"
};

} // namespace

TEST_CASE("Legacy configuration of a 3MF project is imported as its INI", "[config][legacy_import]")
{
    const std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    const Temp3mf project{
        {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", project_config_of(lines)}}
    };

    const Biz::LegacyConfigImport from_project{Biz::import_legacy_config_from_3mf(project.path())};
    const Biz::LegacyConfigImport from_ini{
        Biz::import_legacy_config_file(fixture_path("legacy_2_9_7_mk4s_e2e.ini"))
    };
    INFO(describe(from_project.report));
    CHECK(from_project.config == from_ini.config);
    CHECK(from_project.metadata.printer_model == "MK4S");
    // PrusaSlicer 2.x reads the lines of a project from the last one: the same issues, in another
    // order.
    CHECK(from_project.report.issues.size() == from_ini.report.issues.size());
    CHECK(std::ranges::is_permutation(from_project.report.issues, from_ini.report.issues));
    CHECK(from_project.report.imported_keys.size() == from_ini.report.imported_keys.size());
    check_accounting(from_project.report, keys_of(lines));
}

TEST_CASE(
    "Legacy configuration of a 3MF project keeps the first value of a key",
    "[config][legacy_import]"
)
{
    // Projects older than PrusaSlicer 2.0 can have a key twice; PrusaSlicer 2.x keeps the first value.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    lines.insert(lines.begin() + 1, "perimeters = 7");
    lines.push_back("perimeters = 2");
    const Temp3mf project{
        {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", project_config_of(lines)}}
    };
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_from_3mf(project.path())};
    CHECK(
        std::get<Domain::ConfigPackFDM>(imported.config).print.items.opt("perimeters").get<int>()
        == 7
    );
}

TEST_CASE(
    "Legacy configuration of a 3MF project needs a project of PrusaSlicer 2.x",
    "[config][legacy_import]"
)
{
    SECTION("a project of PrusaSlicer 3.0")
    {
        const Temp3mf project{
            {{"3D/3dmodel.model", MODEL}, {"Metadata/PrusaSlicer3_project.json", "{}"}}
        };
        CHECK_THROWS_WITH(
            Biz::import_legacy_config_from_3mf(project.path()),
            Catch::Matchers::ContainsSubstring("PrusaSlicer 3.0")
        );
    }
    SECTION("a 3MF without a configuration")
    {
        const Temp3mf project{{{"3D/3dmodel.model", MODEL}}};
        CHECK_THROWS_WITH(
            Biz::import_legacy_config_from_3mf(project.path()),
            Catch::Matchers::ContainsSubstring("no configuration")
        );
    }
    SECTION("not a 3MF")
    {
        CHECK_THROWS(Biz::import_legacy_config_from_3mf(fixture_path("legacy_2_9_7_mk4s_e2e.ini")));
    }
}

TEST_CASE(
    "Legacy configuration of a 3MF project keeps a string value as written",
    "[config][legacy_import]"
)
{
    // PrusaSlicer 2.9.7 writes "; key = value" with the serialized value after the single space
    // of the delimiter: leading and trailing spaces are part of the value, a newline is "\n", a
    // backslash "\\".
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    const auto gcode = std::ranges::
        find_if(lines, [](const std::string& line) { return line.starts_with("start_gcode = "); });
    REQUIRE(gcode != lines.end());
    *gcode = R"(start_gcode =   M117 a=b\nM117 back\\slash  )";
    const Temp3mf project{
        {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", project_config_of(lines)}}
    };
    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_from_3mf(project.path())};
    INFO(describe(imported.report));
    CHECK(
        std::get<Domain::ConfigPackFDM>(imported.config)
            .printer.items.opt("start_gcode")
            .get<std::string>()
        == "  M117 a=b\nM117 back\\slash  "
    );
}

TEST_CASE(
    "Legacy configuration of a 3MF project written by PrusaSlicer 3.0 is refused",
    "[config][legacy_import]"
)
{
    // A legacy configuration member with the generator line of PrusaSlicer 3.0, without the project
    // file of 3.0: refused before anything is converted.
    std::string config{project_config_of(read_lines("legacy_2_9_7_mk4s_e2e.ini"))};
    const std::string generator{"; generated by PrusaSlicer 2.9.7 "};
    REQUIRE(config.starts_with(generator));
    config.replace(0, generator.size(), "; generated by PrusaSlicer 3.0.0-alpha1 ");
    const Temp3mf project{{{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", config}}};
    CHECK_THROWS_AS(
        Biz::import_legacy_config_from_3mf(project.path()),
        Biz::LegacyConfigWrittenBy3_0
    );
    // The project file of PrusaSlicer 3.0 is refused the same way.
    const Temp3mf project_3_0{
        {{"3D/3dmodel.model", MODEL}, {"Metadata/PrusaSlicer3_project.json", "{}"}}
    };
    CHECK_THROWS_AS(
        Biz::import_legacy_config_from_3mf(project_3_0.path()),
        Biz::LegacyConfigWrittenBy3_0
    );
}

TEST_CASE(
    "Legacy configuration of a 2.x 3MF project with a key new in PrusaSlicer 3.0 is imported",
    "[config][legacy_import]"
)
{
    // Fork-Issue #774: Import Config from Project (2.x only) accepts a configuration member with
    // the generator line of PrusaSlicer 2.x and a key new in 3.0. It is migrated from 2.x
    // (filament_change_time from the load and unload times), and the key keeps its value.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    lines.push_back("first_layer_solid_infill_speed = 30");
    const Temp3mf project{
        {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", project_config_of(lines)}}
    };
    std::optional<Biz::LegacyConfigImport> imported;
    REQUIRE_NOTHROW(imported.emplace(Biz::import_legacy_config_from_3mf(project.path())));
    INFO(describe(imported->report));
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported->config)};
    CHECK(fdm.printer.items.opt("filament_change_time").get<double>() == Catch::Approx(10.5));
    CHECK(
        fdm.print.items.opt("first_layer_solid_infill_speed")
            .get<Domain::FloatOrPercentage>()
            .float_value()
        == Catch::Approx(30.0)
    );
    const Biz::LegacyImportIssue* kept{
        find_issue(imported->report, "first_layer_solid_infill_speed")
    };
    REQUIRE(kept != nullptr);
    CHECK(kept->kind == Biz::LegacyImportIssue::Kind::Check);
    CHECK(kept->new_value == "30");
}

TEST_CASE(
    "Legacy import of PrusaSlicer 2.x only refuses a configuration of PrusaSlicer 3.0",
    "[config][legacy_import]"
)
{
    // A key that only PrusaSlicer 3.0 has. The CLI (LegacyConfigWriters::Any) takes it as it is.
    const TempIni written_by_3_0{"printer_technology = FFF\nfilament_change_time = 12\n"};
    CHECK_NOTHROW(Biz::import_legacy_config_files({written_by_3_0.path()}));
    CHECK_THROWS_AS(
        Biz::import_legacy_config_files({written_by_3_0.path()}, Biz::LegacyConfigWriters::Only2x),
        Biz::LegacyConfigWrittenBy3_0
    );
    CHECK_NOTHROW(
        Biz::import_legacy_config_files(
            {fixture_path("legacy_2_9_7_mk4s_e2e.ini")},
            Biz::LegacyConfigWriters::Only2x
        )
    );
}

TEST_CASE(
    "Legacy configuration of a 3MF project that cannot be extracted is refused",
    "[config][legacy_import]"
)
{
    const std::string member{"Metadata/Slic3r_PE.config"};
    const Temp3mf project{
        {{"3D/3dmodel.model", MODEL},
         {member, project_config_of(read_lines("legacy_2_9_7_mk4s_e2e.ini"))}}
    };
    // Corrupt the CRC of the configuration in the central directory: the archive opens and lists
    // the member, its extraction fails.
    std::string bytes;
    {
        boost::nowide::ifstream file(project.path(), std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>{file}, {});
    }
    const std::string central_header{"PK\x01\x02", 4};
    std::size_t corrupted{0};
    for (std::size_t at{bytes.find(central_header)}; at != std::string::npos;
         at = bytes.find(central_header, at + 1))
    {
        if (bytes.compare(at + 46, member.size(), member) == 0) {
            bytes[at + 16] = static_cast<char>(bytes[at + 16] ^ 0xff);
            ++corrupted;
        }
    }
    REQUIRE(corrupted == 1);
    {
        boost::nowide::ofstream file(project.path(), std::ios::binary | std::ios::trunc);
        file << bytes;
    }
    CHECK_THROWS_WITH(
        Biz::import_legacy_config_from_3mf(project.path()),
        Catch::Matchers::ContainsSubstring("cannot be read")
    );
}

TEST_CASE(
    "Legacy configuration of a 3MF project without a generator line keeps its first line",
    "[config][legacy_import]"
)
{
    // A member without the "; generated by" line starts with a configuration line.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    std::erase_if(
        lines,
        [](const std::string& line)
        { return line.empty() || line.front() == '#' || line.starts_with("perimeters = "); }
    );
    lines.insert(lines.begin(), "perimeters = 4");
    std::string config;
    for (const std::string& line : lines)
        config += "; " + line + "\n";
    REQUIRE(config.starts_with("; perimeters = 4\n"));
    const Temp3mf project{{{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", config}}};

    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_from_3mf(project.path())};
    INFO(describe(imported.report));
    CHECK(
        std::get<Domain::ConfigPackFDM>(imported.config).print.items.opt("perimeters").get<int>()
        == 4
    );
    const std::vector<std::string>& imported_keys{imported.report.imported_keys};
    CHECK(std::ranges::find(imported_keys, "perimeters") != imported_keys.end());
    check_accounting(imported.report, keys_of(lines));
}

TEST_CASE(
    "Legacy configuration of a 3MF project imports the value of a key written twice that 2.x uses",
    "[config][legacy_import]"
)
{
    // PrusaSlicer 2.x uses the first value; a later one that cannot be read does not change it.
    std::vector<std::string> lines{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    REQUIRE(
        std::ranges::find_if(
            lines,
            [](const std::string& line) { return line.starts_with("fill_pattern = "); }
        )
        != lines.end()
    );
    lines.push_back("fill_pattern = no_such_pattern");
    const Temp3mf project{
        {{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", project_config_of(lines)}}
    };
    const Biz::LegacyConfigImport from_project{Biz::import_legacy_config_from_3mf(project.path())};
    const Biz::LegacyConfigImport from_ini{
        Biz::import_legacy_config_file(fixture_path("legacy_2_9_7_mk4s_e2e.ini"))
    };
    INFO(describe(from_project.report));
    CHECK(from_project.config == from_ini.config);
}

TEST_CASE(
    "Legacy configuration of a 3MF project splits a key written twice at a bare CR",
    "[config][legacy_import]"
)
{
    // PrusaSlicer 2.x ends a record at a CR or an LF: the later fill_pattern (not used) and
    // perimeters are two records, and perimeters is imported.
    const std::vector<std::string> fixture{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    std::vector<std::string> lines{fixture};
    std::erase_if(lines, [](const std::string& line) { return line.starts_with("perimeters = "); });
    lines.push_back("fill_pattern = rectilinear\r; perimeters = 4");
    // The same with CRLF line endings.
    const std::string ending{GENERATE(std::string{"\n"}, std::string{"\r\n"})};
    CAPTURE(ending == "\n" ? "LF" : "CRLF");
    std::string config{
        "; generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC" + ending + ending
    };
    for (const std::string& line : lines)
        if (!line.empty() && line.front() != '#')
            config += "; " + line + ending;
    REQUIRE(config.find("; fill_pattern = rectilinear\r; perimeters = 4") != std::string::npos);
    const Temp3mf project{{{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", config}}};

    const Biz::LegacyConfigImport from_project{Biz::import_legacy_config_from_3mf(project.path())};
    const Biz::LegacyConfigImport from_ini{
        Biz::import_legacy_config_file(fixture_path("legacy_2_9_7_mk4s_e2e.ini"))
    };
    INFO(describe(from_project.report));
    CHECK(
        std::get<Domain::ConfigPackFDM>(from_project.config)
            .print.items.opt("perimeters")
            .get<int>()
        == 4
    );
    const std::vector<std::string>& imported_keys{from_project.report.imported_keys};
    CHECK(std::ranges::find(imported_keys, "perimeters") != imported_keys.end());
    CHECK(from_project.config == from_ini.config);
    CHECK(std::ranges::is_permutation(from_project.report.issues, from_ini.report.issues));
    check_accounting(from_project.report, keys_of(fixture));
}

TEST_CASE(
    "Legacy configuration of a 3MF project keeps both values of a key written twice in two meanings",
    "[config][legacy_import]"
)
{
    // skirt_height = -1 is how older versions wrote an enabled draft shield: PrusaSlicer 2.x reads
    // it as draft_shield = enabled, and the first skirt_height = 2 as the skirt height.
    const std::vector<std::string> fixture{read_lines("legacy_2_9_7_mk4s_e2e.ini")};
    std::vector<std::string> lines{fixture};
    std::erase_if(
        lines,
        [](const std::string& line)
        { return line.starts_with("draft_shield = ") || line.starts_with("skirt_height = "); }
    );
    REQUIRE(lines.size() + 2 == fixture.size());
    lines.push_back("skirt_height = 2\r; skirt_height = -1");
    const std::string ending{GENERATE(std::string{"\n"}, std::string{"\r\n"})};
    CAPTURE(ending == "\n" ? "LF" : "CRLF");
    std::string config{
        "; generated by PrusaSlicer 2.9.7 on 2026-12-07 at 05:53:14 UTC" + ending + ending
    };
    for (const std::string& line : lines)
        if (!line.empty() && line.front() != '#')
            config += "; " + line + ending;
    REQUIRE(config.find("; skirt_height = 2\r; skirt_height = -1" + ending) != std::string::npos);
    const Temp3mf project{{{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", config}}};

    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_from_3mf(project.path())};
    INFO(describe(imported.report));
    const auto& print{std::get<Domain::ConfigPackFDM>(imported.config).print.items};
    CHECK(print.opt("draft_shield").get<Domain::DraftShield>() == Domain::DraftShield::dsEnabled);
    CHECK(print.opt("skirt_height").get<int>() == 2);
}

TEST_CASE(
    "Legacy configuration of a 3MF project that is empty is refused",
    "[config][legacy_import]"
)
{
    const Temp3mf project{{{"3D/3dmodel.model", MODEL}, {"Metadata/Slic3r_PE.config", ""}}};
    CHECK_THROWS_WITH(
        Biz::import_legacy_config_from_3mf(project.path()),
        Catch::Matchers::ContainsSubstring("no configuration")
    );
}

TEST_CASE(
    "Legacy configuration of a project of PrusaSlicer 2.9.6 is imported",
    "[config][legacy_import]"
)
{
    // A project saved by PrusaSlicer 2.9.6 (an XL with 5 tools).
    const std::string path{fixture_path("fdm_roundtrip1.3mf")};
    std::string member;
    {
        Biz::Algorithms::ZipArchive archive{
            Biz::Algorithms::ZipArchive::open(path, Biz::Algorithms::ZipArchive::Mode::Read)
        };
        REQUIRE(archive.is_open());
        const int index{archive.locate_file("Metadata/Slic3r_PE.config")};
        REQUIRE(index >= 0);
        mz_zip_archive_file_stat stat{};
        REQUIRE(archive.stat_file(index, stat));
        member.resize(static_cast<std::size_t>(stat.m_uncomp_size));
        REQUIRE(
            archive.extract_entry_to(static_cast<mz_uint>(index), member.data(), member.size())
        );
    }
    std::vector<std::string> lines;
    std::istringstream input{member};
    for (std::string line; std::getline(input, line);)
        if (line.starts_with("; ") && line.find(" = ") != std::string::npos)
            lines.push_back(line.substr(2));
    REQUIRE(lines.size() > 100);

    const Biz::LegacyConfigImport imported{Biz::import_legacy_config_from_3mf(path)};
    INFO(describe(imported.report));
    CHECK(imported.metadata.printer_model == "XL5IS");
    const auto& fdm{std::get<Domain::ConfigPackFDM>(imported.config)};
    CHECK(fdm.print.items.opt("perimeters").get<int>() == 2);
    check_accounting(imported.report, keys_of(lines));
}

TEST_CASE("Legacy import report lists each issue on a line", "[config][legacy_import]")
{
    Biz::LegacyImportReport report;
    report.issues.push_back({Biz::LegacyImportIssue::Kind::Approximated,
                             "avoid_crossing_perimeters_max_detour", "20%",
                             "avoid_crossing_perimeters_max_detour", "0", "No limit."});
    report.issues.push_back({Biz::LegacyImportIssue::Kind::Dropped, "post_process", "/usr/bin/true", {}, {}, "Not run."});
    CHECK(Biz::format_legacy_import_report(report) ==
          "approximated: avoid_crossing_perimeters_max_detour = 20% -> avoid_crossing_perimeters_max_detour = 0. No limit.\n"
          "not imported: post_process = /usr/bin/true. Not run.\n");
    CHECK(Biz::format_legacy_import_report({}).empty());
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
