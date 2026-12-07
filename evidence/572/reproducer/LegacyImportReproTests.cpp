#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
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
    const auto [key, value] = GENERATE(
        std::pair<std::string, std::string>{"perimeters", "three"},
        std::pair<std::string, std::string>{"printhost_authorization_type", ""},
        std::pair<std::string, std::string>{"layer_height", "thin"},
        std::pair<std::string, std::string>{"thumbnails", "16x16/XYZ"}
    );
    CAPTURE(key, value);
    const TempIni ini{fixture_with("legacy_2_9_7_mk4s_full.ini", {{key, value}})};
    CHECK_NOTHROW(Biz::load_config_from_legacy_file(ini.path()));
}

TEST_CASE("Legacy import survives any broken value", "[config][legacy_import]")
{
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
        CHECK_NOTHROW(Biz::load_config_from_legacy_file(ini.path()));
    }
}

} // namespace Slic3r::Test
