#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <iostream>
#include <map>

#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Config/ConfigSerialize.hpp"
#include "Slic3r/Biz/Config/3mf_legacy.hpp"
#include "Slic3r/Biz/Config/Legacy/PrintConfig.hpp"
#include "Slic3r/Biz/Algorithms/AABBMesh.hpp"
#include "Slic3r/Biz/Algorithms/SlaPoints.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include <boost/regex.hpp>
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/ResultLoad3mf.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Domain/Project.hpp"

#include "Slic3r/TestUtils/HwConfigUtils.hpp"
#include "boost/filesystem/path.hpp"
#include "boost/nowide/filesystem.hpp"
#include "Slic3r/Assert.hpp"

#include "boost/nowide/fstream.hpp"
#include "boost/filesystem.hpp"
#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/algorithm/string/trim.hpp>
#include "miniz.h"

namespace Slic3r::Test {

namespace fs = boost::filesystem;
using Domain::PrinterTechnology;


class TempFile {
public:
    TempFile() {
        boost::system::error_code ec;
        m_path = fs::temp_directory_path() / fs::unique_path(ec);
        ASSERT(! ec);
        boost::nowide::ofstream file(m_path.string()); // create file
        ASSERT(bool(file));
    }
    ~TempFile() {
        boost::system::error_code ec;
        if (fs::exists(m_path, ec) && ! ec)
            fs::remove(m_path, ec);
    }
    std::string get_path() const { return m_path.string(); }
private:
    fs::path m_path;
};


static std::vector<std::string> compare_files_by_lines(std::istream& a, std::istream& b)
{
    std::set<std::string> lines_a;
    std::set<std::string> lines_b;
    std::string line;
    while (a) {
        std::getline(a, line);
        if (! line.empty())
            lines_a.insert(line);
    }
    while (b) {
        std::getline(b, line);
        if (! line.empty())
            lines_b.insert(line);
    }

    ASSERT(!lines_a.empty());
    ASSERT(!lines_b.empty());

    std::vector<std::string> result;
    std::set_symmetric_difference(
        lines_a.begin(), lines_a.end(), lines_b.begin(), lines_b.end(), std::back_inserter(result)
    );

    return result;
}

static std::vector<std::string> roundtrip_and_get_diff_lines(const fs::path& filename)
{
    Domain::ConfigPack cfg = Biz::load_config_from_legacy_file(filename.string());

    // HwConfig cannot be loaded just from ini, hence the nozzle diameters are lost.
    // Mock the hw config, to mirror the ini.
    Domain::Preset::HwPrinterConfig hw_config{Test::create_dummy_hw_config(1, 0.4)};
    hw_config.feeders[{0}] = Domain::Preset::HwFeederConfig{.slot_count = 5};

    // Serialize the config again in the legacy format.
    std::stringstream ss;
    std::visit([&](auto&& cfg) { ss << Biz::serialize_as_legacy_config(cfg, hw_config); }, cfg);
    ss.seekg(0);

    boost::nowide::ifstream original_stream{filename};

    // Get all lines which are in one file but not in the other.
    return compare_files_by_lines(ss, original_stream);
}

static void remove_lines_which_start_with(std::vector<std::string>& lines, const std::vector<std::string>& allowed_diffs_starts)
{
    lines.erase(std::remove_if(lines.begin(), lines.end(),
        [&allowed_diffs_starts](std::string s) {
            return std::any_of(allowed_diffs_starts.begin(), allowed_diffs_starts.end(),
                [&s](const std::string& m) {
                    boost::trim(s);
                    return boost::starts_with(s, m);
                });
        }), lines.end());
}


TEST_CASE("SLA INI roundtrip", "[config]")
{
    std::vector<std::string> diff_lines = roundtrip_and_get_diff_lines(fs::path(TEST_DATA_DIR) / "test_sla.ini");
    remove_lines_which_start_with(diff_lines, {"# generated", "printer_model", "material_vendor",
        "default_sla_print_profile", "default_sla_material_profile", "compatible_prints",
        "compatible_printers_condition_cummulative", "printer_notes", "printer_settings_id",
        "printer_variant", "sla_material_settings_id", "sla_print_settings_id"});
    REQUIRE(diff_lines.empty());
}

TEST_CASE("FDM INI roundtrip", "[config]")
{
    std::vector<std::string> diff_lines = roundtrip_and_get_diff_lines(fs::path(TEST_DATA_DIR) / "test_fdm.ini");
    remove_lines_which_start_with(
        diff_lines,
        {
            "# generated",
            "compatible_printers_condition_cummulative",
            "default_filament_profile",
            "default_print_profile",
            "filament_settings_id",
            "print_host",
            "print_settings_id",
            "printhost_apikey",
            "printhost_cafile",
            "printer_settings_id",

            // In slicer 3 filament_load_time and filament_unload_time became filament_change_time.
            // Also, 4 new parameters were introduced:
            // - enable_pressure_advance_during_ramming
            // - stuck_filament_detection
            // - filament_ramming_initial_delay
            // - filament_ramming_temperature_delta
            "enable_pressure_advance_during_ramming",
            "filament_change_time",
            "filament_load_time",
            "filament_ramming_initial_delay",
            "filament_ramming_temperature_delta",
            "filament_unload_time",
            "stuck_filament_detection",

            // Since PrusaSlicer 3.0.0, brim_type is the primary on/off control, and brim_width defaults to 5mm.
            // Legacy configs with brim_width = 0 (brim off) are migrated to brim_type = no_brim
            // with brim_width = 5, so these two keys intentionally differ after a roundtrip.
            "brim_type",
            "brim_width",

            // Since PrusaSlicer 3.0.0, support_material is a single enum (SupportMode) that replaces the
            // legacy support_material + support_material_auto bool pair. support_material_auto is consumed
            // by the migration and dropped, so these two keys intentionally differ after a roundtrip.
            "support_material",
            "support_material_auto",

            // The 2.x first layer infill speed is the solid infill speed: the migration of 2.x
            // configurations moves it to first_layer_solid_infill_speed (as for 2.x projects).
            "first_layer_infill_speed",
            "first_layer_solid_infill_speed",

            // The G-code post-processors are new in PrusaSlicer 3.0.0.
            "print_post_processors",
            "printer_post_processors",
            // The post-processing scripts of PrusaSlicer 2.x are removed (they never run).
            "post_process",
        }
    );
    for (const std::string& line : diff_lines) {
        std::cout << line << "\n";
    }
    REQUIRE(diff_lines.empty());
}

TEST_CASE("The G-code post-processor entries survive the legacy INI", "[config]")
{
    Domain::ConfigPack config =
        Biz::load_config_from_legacy_file((fs::path(TEST_DATA_DIR) / "test_fdm.ini").string());
    auto& fdm = std::get<Domain::ConfigPackFDM>(config);
    // JSON with quotes, separators, a backslash and a line break in a string.
    const std::vector<std::string> print_entries{
        R"({"plugin":"org.test.a","version":"1.0.0","enabled":true,"params":{"text":"a; b, \"c\" \\ d\ne","n":2}})",
        R"({"plugin":"org.test.b","version":"2.1.0","enabled":false,"params":{}})",
    };
    const std::vector<std::string> printer_entries{
        R"({"plugin":"org.test.c","version":"0.1.0","enabled":true,"params":{"ratio":0.5,"on":true}})",
    };
    fdm.print.items.opt("print_post_processors").set(print_entries);
    fdm.printer.items.opt("printer_post_processors").set(printer_entries);

    Domain::Preset::HwPrinterConfig hw_config{Test::create_dummy_hw_config(1, 0.4)};
    TempFile file;
    {
        boost::nowide::ofstream out(file.get_path());
        out << Biz::serialize_as_legacy_config(config, hw_config);
    }
    const Domain::ConfigPack loaded = Biz::load_config_from_legacy_file(file.get_path());
    const auto& loaded_fdm          = std::get<Domain::ConfigPackFDM>(loaded);
    CHECK(
        loaded_fdm.print.items.opt("print_post_processors").get<std::vector<std::string>>()
        == print_entries
    );
    CHECK(
        loaded_fdm.printer.items.opt("printer_post_processors").get<std::vector<std::string>>()
        == printer_entries
    );
}

class Zip {
public:

    using FileData = std::vector<std::byte>;

    /** Load zip files to memory */
    Zip(const char* filename) {
        const auto mz_zip_deleter{[](mz_zip_archive* ptr){
            mz_zip_reader_end(ptr);
            delete ptr;
        }};
        const auto mz_zip_creator{[](){
            auto result{new mz_zip_archive};
            memset(result, 0, sizeof(*result));
            return result;
        }};

        const std::unique_ptr<mz_zip_archive, decltype(mz_zip_deleter)>
            zip_archive{mz_zip_creator(), mz_zip_deleter};

        if (!mz_zip_reader_init_file(zip_archive.get(), filename, 0)) {
            throw std::runtime_error{"Could not open zip file!"};
        }

        const mz_uint num_files{mz_zip_reader_get_num_files(zip_archive.get())};


        for (mz_uint i = 0; i < num_files; i++) {
            mz_zip_archive_file_stat file_stat;
            if (!mz_zip_reader_file_stat(zip_archive.get(), i, &file_stat)) {
                throw std::runtime_error{"Failed to read filename from zip!"};
            }

            const auto mz_file_data_deleter{[](void* ptr){
                mz_free(ptr);
            }};
            size_t file_data_size;
            const std::unique_ptr<void, decltype(mz_file_data_deleter)>
                file_data{mz_zip_reader_extract_to_heap(zip_archive.get(), i, &file_data_size, 0), mz_file_data_deleter};

            if (!file_data) {
                throw std::runtime_error{"Failed to read file from zip!"};
            }

            const auto data{static_cast<std::byte*>(file_data.get())};
            m_files.insert({file_stat.m_filename, FileData(data, data + file_data_size)});
        }
    }

    const std::map<std::string, FileData>& files() const {
        return m_files;
    }

private:
    std::map<std::string, FileData> m_files;
};

std::string to_string(const Zip::FileData& data) {
    return std::string(reinterpret_cast<const char*>(data.data()), data.size());
}

std::istringstream as_istream(const Zip::FileData& data) {
    return std::istringstream{to_string(data)};
}

std::vector<std::string> compare_files_by_lines(const Zip::FileData& a, const Zip::FileData& b) {
    std::istringstream a_stream{as_istream(a)};
    std::istringstream b_stream{as_istream(b)};
    return compare_files_by_lines(a_stream, b_stream);
}

std::string to_string(const std::vector<std::string>& vec) {
    std::ostringstream oss;
    for (const std::string& s : vec) {
        oss << s << "\n";
    }
    return oss.str();
}

const std::string config_file{"Metadata/Slic3r_PE.config"};
const std::string model_config_file{"Metadata/Slic3r_PE_model.config"};
const std::string config_ranges_file{"Metadata/Prusa_Slicer_layer_config_ranges.xml"};
const std::string model_file{"3D/3dmodel.model"};

const std::map<std::string, std::vector<std::string>> fdm_whitelist{
    {config_file, {
        // The 2.x first layer infill speed is migrated to the first layer solid infill speed.
        "; first_layer_infill_speed",
        "; first_layer_solid_infill_speed",
        "; compatible_printers_condition_cummulative",
        "; default_filament_profile",
        "; default_print_profile",
        "; extruder",
        "; filament_settings_id",
        "; generated",
        "; print_host",
        "; print_settings_id",
        "; printhost_apikey",
        "; printhost_cafile",
        "; printer_settings_id",
        "; enable_pressure_advance_during_ramming",
        "; filament_change_time",
        "; filament_load_time",
        "; filament_ramming_initial_delay",
        "; filament_ramming_temperature_delta",
        "; filament_unload_time",
        "; stuck_filament_detection",
        "; brim_type",
        "; brim_width",
        "; support_material",
        "; support_material_auto",
        // The G-code post-processors are new in PrusaSlicer 3.0.0.
        "; print_post_processors",
        "; printer_post_processors",
        // The post-processing scripts of PrusaSlicer 2.x are removed (they never run).
        "; post_process",
    }},
    {model_config_file, {
        "<metadata type=\"volume\" key=\"matrix\"",
        "<metadata type=\"object\" key=\"matrix\"",
        "<metadata type=\"volume\" key=\"wipe_into_infill\" value=\"0\"/>",
        "<metadata type=\"object\" key=\"extruder\" value=\"0\"/>",
        "<metadata type=\"object\" key=\"wipe_into_objects\" value=\"0\"/>",
    }},
    {config_ranges_file, {
        "<option opt_key=\"wipe_into_infill\">0</option>"
    }},
    {model_file, {
        "<metadata name=\"Application\">",
        "<metadata name=\"Description\">",
        "<metadata name=\"Title\">",
        "<metadata name=\"CreationDate\">",
        "<metadata name=\"ModificationDate\">",
        "<vertex x="
    }},
};

const std::map<std::string, std::vector<std::string>> sla_whitelist{
    {config_file, {
        "; generated",
        "; printer_model",
        "; material_vendor",
        "; default_sla_print_profile",
        "; default_sla_material_profile",
        "; compatible_prints",
        "; compatible_printers_condition_cummulative",
        "; printer_notes",
        "; printer_settings_id",
        "; printer_variant",
        "; print_host",
        "; printhost_apikey",
        "; printhost_cafile",
        "; sla_material_settings_id",
        "; sla_print_settings_id"
    }},
    {model_config_file, {
        "<metadata type=\"volume\" key=\"matrix\"",
        "<metadata type=\"object\" key=\"matrix\"",

        // Historicaly SLA could contain FDM keys. Now it always contains them.
        "<metadata type=\"object\" key=\"extruder\" value=\"0\"/>",
        "<metadata type=\"object\" key=\"extruder\" value=\"0\"/>",
        "<metadata type=\"volume\" key=\"wipe_into_infill\" value=\"0\"/>",
        "<metadata type=\"object\" key=\"wipe_into_objects\" value=\"0\"/>",
    }},
    {model_file, {
        "<metadata name=\"Application\">",
        "<metadata name=\"Description\">",
        "<metadata name=\"Title\">",
        "<metadata name=\"CreationDate\">",
        "<metadata name=\"ModificationDate\">",
        "<vertex x="
    }},
};

const std::vector<std::string> fdm_files_to_compare{
    "[Content_Types].xml",
    //"Metadata/thumbnail.png",
    "_rels/.rels",
    model_file,
    config_ranges_file,
    "Metadata/Prusa_Slicer_custom_gcode_per_print_z.xml",
    "Metadata/Prusa_Slicer_wipe_tower_information.xml",
    config_file,
    model_config_file
};

const std::vector<std::string> sla_files_to_compare{
    "[Content_Types].xml",
    //"Metadata/thumbnail.png",
    "_rels/.rels",
    model_file,
    "Metadata/Slic3r_PE_sla_drain_holes.txt",
    config_file,
    model_config_file
};

void compare_3mfs(const Zip& a, const Zip& b, const Domain::PrinterTechnology technology) {
    const auto& files_to_comapare{
        technology == PrinterTechnology::FFF ? fdm_files_to_compare : sla_files_to_compare
    };
    for (const std::string& filename : files_to_comapare) {
        std::vector<std::string> diff_lines{
            compare_files_by_lines(a.files().at(filename), b.files().at(filename))
        };
        INFO(filename);
        if (technology == PrinterTechnology::FFF && fdm_whitelist.contains(filename)) {
            remove_lines_which_start_with(diff_lines, fdm_whitelist.at(filename));
        }
        if (technology == PrinterTechnology::SLA && sla_whitelist.contains(filename)) {
            remove_lines_which_start_with(diff_lines, sla_whitelist.at(filename));
        }
        INFO(to_string(diff_lines));
        CHECK(diff_lines.empty());
    }
}

constexpr bool debug_files{false};

TEST_CASE("Legacy spiral_vase is converted to the vase mode layer", "[config]")
{
    boost::nowide::ifstream input((fs::path(TEST_DATA_DIR) / "test_fdm.ini").string());
    REQUIRE(bool(input));
    std::string ini;
    bool spiral_vase_found{false};
    for (std::string line; std::getline(input, line);) {
        if (line.starts_with("spiral_vase")) {
            line              = "spiral_vase = 1";
            spiral_vase_found = true;
        }
        ini += line + "\n";
    }
    REQUIRE(spiral_vase_found);

    TempFile tmp_file;
    {
        boost::nowide::ofstream output(tmp_file.get_path());
        output << ini;
    }

    const Domain::ConfigPack cfg{Biz::load_config_from_legacy_file(tmp_file.get_path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    CHECK_FALSE(fdm.print.items.opt("spiral_vase").get<bool>());
    REQUIRE(fdm.macro_overrides.contains(Domain::vase_mode_layer_id()));
    const Domain::MacroOverridesLayerFDM& layer{
        fdm.macro_overrides.at(Domain::vase_mode_layer_id())};
    CHECK(layer.overrides.overrides.get("spiral_vase"));
    CHECK(layer.slot_overrides.size() == fdm.filament.size());
    CHECK(layer == Domain::make_vase_mode_layer(fdm.filament.size()));
}

TEST_CASE("Legacy per filament enum is converted by name for every filament", "[config]")
{
    const std::string cooling_slowdown_logic{GENERATE(
        std::string{},
        std::string{"consistent_surface"},
        std::string{
            "consistent_surface,consistent_surface,uniform_cooling,consistent_surface,uniform_cooling"
        }
    )};
    boost::nowide::ifstream input((fs::path(TEST_DATA_DIR) / "test_fdm.ini").string());
    REQUIRE(bool(input));
    std::string ini;
    bool value_found{false};
    for (std::string line; std::getline(input, line);) {
        if (line.starts_with("cooling_slowdown_logic")) {
            // A file written by another application may hold fewer values than there are extruders.
            line        = "cooling_slowdown_logic = " + cooling_slowdown_logic;
            value_found = true;
        }
        ini += line + "\n";
    }
    REQUIRE(value_found);

    TempFile tmp_file;
    {
        boost::nowide::ofstream output(tmp_file.get_path());
        output << ini;
    }

    std::vector<std::string> expected_values;
    boost::split(expected_values, cooling_slowdown_logic, boost::is_any_of(","));
    if (cooling_slowdown_logic.empty()) {
        // No value at all, the default is used.
        expected_values = {"uniform_cooling"};
    }

    const Domain::ConfigPack cfg{Biz::load_config_from_legacy_file(tmp_file.get_path())};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    REQUIRE(fdm.filament.size() == 5);
    for (std::size_t i{}; i < fdm.filament.size(); ++i) {
        const std::string& expected{
            expected_values.size() == 1 ? expected_values.front() : expected_values[i]
        };
        CHECK(
            fdm.filament[i]
                .items.opt("cooling_slowdown_logic")
                .get<Domain::EnumWrapper>()
                .get_string()
            == expected
        );
    }
}

namespace {
// Loads test_fdm.ini with the value of @p key replaced by @p value.
Domain::ConfigPack load_test_fdm_ini_with(const std::string& key, const std::string& value)
{
    boost::nowide::ifstream input((fs::path(TEST_DATA_DIR) / "test_fdm.ini").string());
    REQUIRE(bool(input));
    std::string ini;
    bool value_found{false};
    for (std::string line; std::getline(input, line);) {
        if (line.starts_with(key + " =")) {
            line        = key + " = " + value;
            value_found = true;
        }
        ini += line + "\n";
    }
    REQUIRE(value_found);

    TempFile tmp_file;
    {
        boost::nowide::ofstream output(tmp_file.get_path());
        output << ini;
    }
    return Biz::load_config_from_legacy_file(tmp_file.get_path());
}
} // namespace

TEST_CASE("Legacy empty per filament override is not used", "[config]")
{
    // A per filament override is read for every filament, an empty list has no value of any.
    const Domain::ConfigPack cfg{load_test_fdm_ini_with("filament_retract_length", "")};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    REQUIRE(fdm.filament.size() == 5);
    for (const Domain::FilamentSettings& filament : fdm.filament) {
        CHECK_FALSE(filament.overrides.get("retract_length"));
    }
}

TEST_CASE("Legacy layer times keep integral and fractional values", "[config]")
{
    // PrusaSlicer 2.x writes the layer times as integers, 3.0 accepts a fractional value too.
    const std::string key{
        GENERATE(std::string{"slowdown_below_layer_time"}, std::string{"fan_below_layer_time"})
    };
    INFO(key);
    const Domain::ConfigPack cfg{load_test_fdm_ini_with(key, "5,0.8,12,1.5,60")};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    REQUIRE(fdm.filament.size() == 5);
    const std::vector<double> expected{5., 0.8, 12., 1.5, 60.};
    for (std::size_t i{}; i < fdm.filament.size(); ++i) {
        CHECK(fdm.filament[i].items.opt(key).get<double>() == Catch::Approx(expected[i]));
    }

    // Written back in the 2.x format, integral values have no decimal point.
    const std::string ini{
        Biz::serialize_as_legacy_config(cfg, Test::create_dummy_hw_config(5, 0.4))
    };
    CHECK(ini.find("\n" + key + " = 5,0.8,12,1.5,60\n") != std::string::npos);
}

TEST_CASE("Legacy extruder offset has a value per extruder", "[config]")
{
    const Domain::ConfigPack cfg{load_test_fdm_ini_with(
        "extruder_offset",
        GENERATE(
            std::string{},
            std::string{"1x2"},
            std::string{"1x2,3x4"},
            std::string{"1x2,3x4,5x6,7x8,9x10,11x12"}
        )
    )};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    REQUIRE(fdm.tool.size() == 5);
    const auto& extruder_offset{
        fdm.printer.items.opt("extruder_offset").get<std::vector<Domain::Vec2d>>()
    };
    // Missing values repeat the given ones, an empty value keeps the default.
    CHECK(extruder_offset.size() == 5);
}

TEST_CASE("Legacy empty nozzle diameter describes one extruder", "[config]")
{
    const Domain::ConfigPack cfg{load_test_fdm_ini_with("nozzle_diameter", "")};
    const auto& fdm{std::get<Domain::ConfigPackFDM>(cfg)};
    CHECK(fdm.tool.size() == 1);
    CHECK(fdm.filament.size() == 1);
}

TEST_CASE("Legacy 3MF with an empty nozzle value has no nozzle value of any tool", "[config]")
{
    // The value of the key in the configuration of the project is empty, "; key = ".
    const std::string key{
        GENERATE(std::string{"nozzle_diameter"}, std::string{"nozzle_high_flow"})
    };
    INFO(key);

    const fs::path original_path{fs::path(TEST_DATA_DIR) / "fdm_roundtrip1.3mf"};
    const Zip original{original_path.string().c_str()};
    TempFile tmp_file;
    {
        Biz::Algorithms::ZipArchive writer{Biz::Algorithms::ZipArchive::open(
            tmp_file.get_path(),
            Biz::Algorithms::ZipArchive::Mode::Write
        )};
        REQUIRE(writer.is_open());
        bool value_found{false};
        for (const auto& [name, data] : original.files()) {
            std::string content{to_string(data)};
            if (name == config_file) {
                const std::string line_start{"; " + key + " = "};
                const std::size_t begin{content.find("\n" + line_start)};
                REQUIRE(begin != std::string::npos);
                const std::size_t value_begin{begin + 1 + line_start.size()};
                content.erase(value_begin, content.find('\n', value_begin) - value_begin);
                value_found = true;
            }
            REQUIRE(writer.add_entry(name, content.data(), content.size()));
        }
        REQUIRE(value_found);
    }

    Domain::Model model;
    Domain::ConfigPack cfg;
    Biz::LegacyPresetMetadata preset_metadata;
    boost::optional<Slic3r::Semver> prusaslicer_generator_version;
    Domain::WipeTowersOnBeds wipe_towers;
    Domain::CustomGCodesOnBeds custom_gcodes;
    Biz::VirtualExtrudersConfig virtual_extruders_config;
    Slic3rLegacy::load_3mf_legacy(
        tmp_file.get_path().c_str(),
        cfg,
        preset_metadata,
        &model,
        true,
        prusaslicer_generator_version,
        wipe_towers,
        custom_gcodes,
        virtual_extruders_config
    );

    REQUIRE_FALSE(preset_metadata.tools.empty());
    for (const Biz::LegacyHwToolConfig& tool : preset_metadata.tools) {
        if (key == "nozzle_diameter") {
            CHECK_FALSE(tool.nozzle_diameter.has_value());
        } else {
            CHECK_FALSE(tool.nozzle_high_flow.has_value());
        }
    }
}

TEST_CASE("Legacy FDM 3MF roundtrip", "[config]")
{
    for (const std::string& filename : std::vector<std::string>{"fdm_roundtrip1.3mf", "fdm_roundtrip2.3mf"}) {
        Domain::Model model;
        Domain::ConfigPack cfg;
        Biz::LegacyPresetMetadata preset_metadata;
        boost::optional<Slic3r::Semver> prusaslicer_generator_version;
        Domain::WipeTowersOnBeds wipe_towers;
        Domain::CustomGCodesOnBeds custom_gcodes;
        Biz::VirtualExtrudersConfig virtual_extruders_config;
        const fs::path test_file_path{(fs::path(TEST_DATA_DIR) / fs::path{filename})};
        Slic3rLegacy::load_3mf_legacy(
            test_file_path.string().c_str(),
            cfg,
            preset_metadata,
            &model,
            true,
            prusaslicer_generator_version,
            wipe_towers,
            custom_gcodes,
            virtual_extruders_config
        );

        // Hw printer config is NOT loaded, this mock config must match, what is in the 3mf.
        const Domain::Preset::HwPrinterConfig hw_config{Test::create_dummy_hw_config(5, 0.4)};

        TempFile tmp_file;
        const std::string file_path{debug_files ? "new_fdm.3mf" : tmp_file.get_path()};
        Slic3rLegacy::store_3mf_legacy(
            file_path.c_str(),
            &model,
            std::get<Domain::ConfigPackFDM>(cfg),
            hw_config,
            false,
            wipe_towers,
            custom_gcodes
        );

        const Zip original_3mf{test_file_path.string().c_str()};
        const Zip new_3mf{file_path.c_str()};
        compare_3mfs(original_3mf, new_3mf, PrinterTechnology::FFF);
    }
}

TEST_CASE("Legacy SLA 3MF roundtrip", "[config]")
{
    for (const std::string& filename : std::vector<std::string>{"sla_roundtrip1.3mf", "sla_roundtrip2.3mf"}) {
        Domain::Model model;
        Domain::ConfigPack cfg;
        Biz::LegacyPresetMetadata preset_metadata;
        boost::optional<Slic3r::Semver> prusaslicer_generator_version;
        Domain::WipeTowersOnBeds wipe_towers;
        Domain::CustomGCodesOnBeds custom_gcodes;
        Biz::VirtualExtrudersConfig virtual_extruders_config;
        const fs::path test_file_path{(fs::path(TEST_DATA_DIR) / fs::path{filename})};
        Slic3rLegacy::load_3mf_legacy(test_file_path.string().c_str(), cfg, preset_metadata, &model, true, prusaslicer_generator_version, wipe_towers, custom_gcodes, virtual_extruders_config);

        // Hw printer config is NOT loaded, this mock config must match, what is in the 3mf.
        const Domain::Preset::HwPrinterConfig hw_config{Test::create_dummy_hw_config(5, 0.4)};

        TempFile tmp_file;
        const std::string file_path{debug_files ? "new_sla.3mf" : tmp_file.get_path()};
        Slic3rLegacy::store_3mf_legacy(
            file_path.c_str(),
            &model,
            std::get<Domain::ConfigPackSLA>(cfg),
            hw_config,
            false,
            wipe_towers,
            custom_gcodes
        );

        const Zip original_3mf{test_file_path.string().c_str()};
        const Zip new_3mf{file_path.c_str()};
        compare_3mfs(original_3mf, new_3mf, PrinterTechnology::SLA);
    }
}


TEST_CASE("Legacy SLA 3MF support points follow a tilted and scaled instance", "[config]")
{
    namespace SlaPoints = Biz::Algorithms::SlaPoints;

    Domain::Model model;
    Domain::ConfigPack cfg;
    Biz::LegacyPresetMetadata preset_metadata;
    boost::optional<Slic3r::Semver> prusaslicer_generator_version;
    Domain::WipeTowersOnBeds wipe_towers;
    Domain::CustomGCodesOnBeds custom_gcodes;
    Biz::VirtualExtrudersConfig virtual_extruders_config;
    const fs::path test_file_path{fs::path(TEST_DATA_DIR) / "sla_roundtrip1.3mf"};
    REQUIRE(Slic3rLegacy::load_3mf_legacy(test_file_path.string().c_str(), cfg, preset_metadata, &model, true, prusaslicer_generator_version, wipe_towers, custom_gcodes, virtual_extruders_config));
    REQUIRE_FALSE(model.objects.empty());

    // As the old slicer did: the instance carries a tilt and a non-uniform scale, the points
    // are in object coordinates (here on vertices of the first volume).
    Domain::ModelObject& object = *model.objects.front();
    REQUIRE(object.instances.size() == 1);
    Domain::ModelInstance& instance = *object.instances.front();
    instance.set_rotation(Domain::Vec3d{0.4, 0.2, 0.3});
    instance.set_scaling_factor(Domain::Vec3d{1.5, 1., 0.8});
    const Domain::ModelVolume& volume = *object.volumes.front();
    REQUIRE(volume.get_matrix().isApprox(Domain::Transform3d::Identity()));
    Domain::SLA::SupportPoints points;
    const std::vector<Domain::Vec3f>& vertices = volume.mesh().its.vertices;
    for (size_t i = 0; i < vertices.size(); i += std::max<size_t>(1, vertices.size() / 5)) {
        points.push_back(Domain::SLA::SupportPoint{vertices[i], 0.2f});
    }
    SlaPoints::set_support_points_in_object(object, points);
    object.sla_points_status = Domain::SLA::PointsStatus::UserModified;

    const Domain::Preset::HwPrinterConfig hw_config{Test::create_dummy_hw_config(5, 0.4)};
    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-legacy-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "tilted.3mf";
    Slic3rLegacy::store_3mf_legacy(
        file_path.string().c_str(),
        &model,
        std::get<Domain::ConfigPackSLA>(cfg),
        hw_config,
        false,
        wipe_towers,
        custom_gcodes
    );

    // Mark the file as written by PrusaSlicer 2.x, so that it is loaded as a legacy project.
    {
        const Zip written{file_path.string().c_str()};
        Biz::Algorithms::ZipArchive archive =
            Biz::Algorithms::ZipArchive::open(file_path.string(), Biz::Algorithms::ZipArchive::Mode::Write);
        REQUIRE(archive.is_open());
        for (const auto& [name, data] : written.files()) {
            std::string content = to_string(data);
            if (name == model_file) {
                const boost::regex application{R"(PrusaSlicer-[^<]*</metadata>)"};
                content = boost::regex_replace(content, application, "PrusaSlicer-2.9.0</metadata>", boost::format_first_only);
                REQUIRE(content.find("PrusaSlicer-2.9.0") != std::string::npos);
            }
            REQUIRE(archive.add_entry(name, content.data(), content.size()));
        }
        REQUIRE(archive.close());
    }

    // Loading the project bakes the tilt and scale of the instance into the volumes.
    const Domain::Preset::Bundle bundle =
        Biz::Preset::IO::load_bundle(Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir()));
    const Domain::Project project = Biz::FileLoadingLogic::load_file_as_project(file_path, bundle, nullptr);
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE_FALSE(project.model().objects.empty());
    const Domain::ModelObject& loaded = *project.model().objects.front();
    CHECK(loaded.sla_points_status == Domain::SLA::PointsStatus::UserModified);
    const Domain::ModelVolume& loaded_volume = *loaded.volumes.front();
    REQUIRE_FALSE(loaded_volume.get_matrix().isApprox(Domain::Transform3d::Identity()));

    // The points are still on the vertices of the (now transformed) volume.
    const Domain::SLA::SupportPoints loaded_points = SlaPoints::support_points_in_object(loaded);
    REQUIRE(loaded_points.size() == points.size());
    indexed_triangle_set its = loaded_volume.mesh().its;
    for (Domain::Vec3f& vertex : its.vertices) {
        vertex = (loaded_volume.get_matrix() * vertex.cast<double>()).cast<float>();
    }
    const AABBMesh mesh{its};
    for (const Domain::SLA::SupportPoint& point : loaded_points) {
        CHECK(mesh.squared_distance(point.pos.cast<double>()) < 1e-6);
    }
}

namespace {

// Keeps the texts of the info dialogs, answers nothing else.
class InfoRecordingDialogProvider : public Biz::IMessageDialogProvider
{
public:
    std::vector<std::string> infos;

    void show_yesno_dialog(const std::string&, const std::string&, const YesNoCallback&) override {}
    void show_rich_yesno_dialog(
        const std::string&, const std::string&, const std::string&, const YesNoCallback&, const CheckBoxCheckedCallback&
    ) override
    {}
    void show_yesnocancel_dialog(const std::string&, const std::string&, const Button&, const Button&, const Button&)
        override
    {}
    void show_info_dialog(const std::string& text, const std::string&, bool) override { infos.push_back(text); }
    void show_warning_dialog(const std::string&, const std::string&) override {}
    void show_error_dialog(const std::string&, const std::string&) override {}
    std::optional<Biz::StepLoadDialogResult> show_load_step_dialog(const std::string&, double, double, bool) override
    {
        return std::nullopt;
    }
};

} // namespace

TEST_CASE("Legacy 3MF of a single extruder multi-material printer says which multi-material unit it is loaded with", "[config]")
{
    // The 5 extruder project, as if it were saved by a PrusaSlicer 2.x MK3S with single extruder
    // multi material: MK3S has 1 filament slot, its MMU3 variant has 5. The values are as the 3MF
    // stores them (a list quoted, a new line escaped).
    const fs::path original_path{fs::path(TEST_DATA_DIR) / "fdm_roundtrip1.3mf"};
    const Zip original{original_path.string().c_str()};
    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-legacy-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const auto write_3mf = [&](const std::string& file_name, const std::map<std::string, std::string>& values) {
        const fs::path file_path = temp_dir / file_name;
        Biz::Algorithms::ZipArchive writer{
            Biz::Algorithms::ZipArchive::open(file_path.string(), Biz::Algorithms::ZipArchive::Mode::Write)
        };
        REQUIRE(writer.is_open());
        for (const auto& [name, data] : original.files()) {
            std::string content{to_string(data)};
            if (name == config_file) {
                std::map<std::string, std::string> all{
                    {"printer_model", "MK3S"},
                    {"printer_settings_id", "My MK3S"},
                    {"printer_notes", ""},
                    {"single_extruder_multi_material", "1"},
                };
                for (const auto& [key, value] : values)
                    all[key] = value;
                for (const auto& [key, value] : all) {
                    const std::string line_start{"\n; " + key + " = "};
                    const std::size_t begin{content.find(line_start)};
                    if (begin == std::string::npos) {
                        content += "; " + key + " = " + value + "\n";
                        continue;
                    }
                    const std::size_t value_begin{begin + line_start.size()};
                    content.replace(value_begin, content.find('\n', value_begin) - value_begin, value);
                }
            }
            REQUIRE(writer.add_entry(name, content.data(), content.size()));
        }
        REQUIRE(writer.close());
        return file_path;
    };

    const Biz::Preset::IO::BundlePaths paths{Biz::Preset::IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})};
    const Domain::Preset::Bundle bundle{Biz::Preset::IO::load_bundle(paths)};

    SECTION("The default unit")
    {
        InfoRecordingDialogProvider dialog_provider;
        const Domain::Project project =
            Biz::FileLoadingLogic::load_file_as_project(write_3mf("semm.3mf", {}), bundle, &dialog_provider);
        CHECK_FALSE(project.model().objects.empty());
        CHECK(
            std::count(
                dialog_provider.infos.begin(),
                dialog_provider.infos.end(),
                "PrusaSlicer 3.0 loads the printer preset \"My MK3S\" (printer model MK3S, single extruder multi material "
                "with 5 filaments) as Prusa MK3S & MK3S+ MMU3 0.4. It names no multi-material unit, so the newest one for its "
                "printer model is used. If the printer has another multi-material unit, switch the printer to Prusa MK3S "
                "& MK3S+ MMU2S 0.4."
            )
            == 1
        );
    }

    SECTION("The parent preset of the printer, the last one of inherits_cummulative, names the MMU2S")
    {
        InfoRecordingDialogProvider dialog_provider;
        const Domain::Project project = Biz::FileLoadingLogic::load_file_as_project(
            write_3mf(
                "semm-mmu2s.3mf",
                {{"inherits_cummulative", R"("";"";"";"";"";"Original Prusa i3 MK3S & MK3S+ MMU2S")"}}
            ),
            bundle,
            &dialog_provider
        );
        CHECK_FALSE(project.model().objects.empty());
        CHECK(
            std::count(
                dialog_provider.infos.begin(),
                dialog_provider.infos.end(),
                "PrusaSlicer 3.0 loads the printer preset \"My MK3S\" (printer model MK3S, single extruder multi material "
                "with 5 filaments) as Prusa MK3S & MK3S+ MMU2S 0.4. Its parent preset \"Original Prusa i3 MK3S & MK3S+ "
                "MMU2S\" names MMU2S."
            )
            == 1
        );
    }

    SECTION("A tool change by hand (M600) is refused with the advice to use color changes")
    {
        InfoRecordingDialogProvider dialog_provider;
        std::string error;
        try {
            Biz::FileLoadingLogic::load_file_as_project(
                write_3mf("semm-m600.3mf", {{"toolchange_gcode", R"(G1 E-2 F2400\nM600\nG1 E2 F2400)"}}),
                bundle,
                &dialog_provider
            );
        } catch (const Loaded3MFException& exception) {
            error = exception.issue.msg;
        }
        INFO(error);
        CHECK(error.find("lists 5 filaments") != std::string::npos);
        CHECK(
            error.find(
                "Its tool change G-code changes the filament by hand (M600). In PrusaSlicer 3.0, print with one "
                "filament and use color changes instead"
            )
            != std::string::npos
        );
        CHECK(dialog_provider.infos.empty());
    }

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);
    fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), cleanup_error);
}

// The project fdm_roundtrip1.3mf, its model config with the text of each `insert` entry placed
// before the first occurrence of its line.
static fs::path write_legacy_3mf_with_model_config(
    const fs::path& file_path,
    const std::vector<std::pair<std::string, std::string>>& insert
)
{
    const fs::path original_path{fs::path(TEST_DATA_DIR) / "fdm_roundtrip1.3mf"};
    const Zip original{original_path.string().c_str()};
    Biz::Algorithms::ZipArchive writer{Biz::Algorithms::ZipArchive::open(
        file_path.string(),
        Biz::Algorithms::ZipArchive::Mode::Write
    )};
    REQUIRE(writer.is_open());
    for (const auto& [name, data] : original.files()) {
        std::string content{to_string(data)};
        if (name == model_config_file) {
            for (const auto& [line, lines] : insert) {
                const std::size_t begin{content.find(line)};
                REQUIRE(begin != std::string::npos);
                content.insert(begin, lines);
            }
        }
        REQUIRE(writer.add_entry(name, content.data(), content.size()));
    }
    REQUIRE(writer.close());
    return file_path;
}

// Loads the project of PrusaSlicer 2.x at `path` into `model`.
static void load_legacy_model(
    const fs::path& path,
    Domain::Model& model,
    Slic3rLegacy::LegacyObjectSettingsReport* object_settings_report = nullptr
)
{
    Domain::ConfigPack cfg;
    Biz::LegacyPresetMetadata preset_metadata;
    boost::optional<Slic3r::Semver> prusaslicer_generator_version;
    Domain::WipeTowersOnBeds wipe_towers;
    Domain::CustomGCodesOnBeds custom_gcodes;
    Biz::VirtualExtrudersConfig virtual_extruders_config;
    REQUIRE(
        Slic3rLegacy::load_3mf_legacy(
            path.string().c_str(),
            cfg,
            preset_metadata,
            &model,
            true,
            prusaslicer_generator_version,
            wipe_towers,
            custom_gcodes,
            virtual_extruders_config,
            nullptr,
            object_settings_report
        )
    );
}

// Lines of the model config of fdm_roundtrip1.3mf. The object "Shape-Box" (object 1) has a part and
// a negative volume, the object "Merged" (object 2) two parts and two modifiers. The text inserted
// before a volume line goes into that volume.
static const std::string object_1_line{
    "  <metadata type=\"object\" key=\"name\" value=\"Shape-Box\"/>"
};
static const std::string object_2_line{
    "  <metadata type=\"object\" key=\"name\" value=\"Merged\"/>"
};
static const std::string part_2_1_line{
    "   <metadata type=\"volume\" key=\"matrix\" value=\"1 0 0 -102.10668456259913 0 1 0 "
    "165.40760823251742 0 0 1 0 0 0 0 1\"/>"
};
static const std::string part_2_2_line{
    "   <metadata type=\"volume\" key=\"source_offset_x\" value=\"25.526671409606934\"/>"
};
static const std::string modifier_2_1_line{
    "   <metadata type=\"volume\" key=\"source_offset_x\" value=\"-0.11308097839355469\"/>"
};

static std::string object_metadata(const std::string& key, const std::string& value)
{
    return "  <metadata type=\"object\" key=\"" + key + "\" value=\"" + value + "\"/>\n";
}

static std::string volume_metadata(const std::string& key, const std::string& value)
{
    return "   <metadata type=\"volume\" key=\"" + key + "\" value=\"" + value + "\"/>\n";
}

static bool wipe_into_infill(const Domain::ModelVolume& volume)
{
    return volume.volume_settings.items.opt("wipe_into_infill").get<bool>();
}

// The object "Merged" of the loaded model, with its two parts and two modifiers.
static const Domain::ModelObject& merged_object(const Domain::Model& model)
{
    REQUIRE(model.objects.size() == 2);
    const Domain::ModelObject& merged{*model.objects[1]};
    REQUIRE(merged.name == "Merged");
    REQUIRE(merged.volumes.size() == 4);
    REQUIRE(merged.volumes[0]->is_model_part());
    REQUIRE(merged.volumes[1]->is_model_part());
    REQUIRE(merged.volumes[2]->is_modifier());
    REQUIRE(merged.volumes[3]->is_modifier());
    return merged;
}

TEST_CASE(
    "Legacy 3MF object value of an option kept per part in 3.0 applies to its parts",
    "[config]"
)
{
    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-legacy-test-%%%%-%%%%");
    fs::create_directories(temp_dir);

    std::vector<std::pair<std::string, std::string>> insert{
        {object_2_line,
         object_metadata("wipe_into_infill", "1") + object_metadata("infill_extruder", "3")},
        {part_2_2_line, volume_metadata("wipe_into_infill", "0")},
        {object_1_line, object_metadata("wipe_into_infill", "1")},
    };
    const bool modifier_has_value{GENERATE(false, true)};
    if (modifier_has_value)
        insert.push_back({modifier_2_1_line, volume_metadata("wipe_into_infill", "1")});
    const fs::path path{write_legacy_3mf_with_model_config(temp_dir / "object_values.3mf", insert)};

    Domain::Model model;
    Slic3rLegacy::LegacyObjectSettingsReport report;
    load_legacy_model(path, model, &report);

    const Domain::ModelObject& merged{merged_object(model)};
    // A part without its own value takes the value of the object, a part with its own value
    // keeps it.
    CHECK(wipe_into_infill(*merged.volumes[0]));
    CHECK_FALSE(wipe_into_infill(*merged.volumes[1]));
    // The parts have different values, so the value of the regions a modifier modifies is not
    // known: a modifier keeps its own value, or its default.
    CHECK(wipe_into_infill(*merged.volumes[2]) == modifier_has_value);
    CHECK_FALSE(wipe_into_infill(*merged.volumes[3]));
    // The modifier without its own value is reported.
    CHECK(report.dropped.empty());
    REQUIRE(report.modifier_defaults.size() == 1);
    CHECK(report.modifier_defaults[0].name == "Merged");
    CHECK(report.modifier_defaults[0].index == 1);
    CHECK(report.modifier_defaults[0].keys == std::vector<std::string>{"wipe_into_infill"});

    // An option the object settings hold stays with the object and is not copied to the parts.
    REQUIRE(merged.object_settings.overrides.get("infill_extruder").has_value());
    CHECK(merged.object_settings.overrides.get("infill_extruder")->get<int>() == 3);
    for (const auto& volume : merged.volumes)
        CHECK_FALSE(volume->volume_settings.overrides.get("infill_extruder").has_value());

    const Domain::ModelObject& shape_box{*model.objects[0]};
    REQUIRE(shape_box.name == "Shape-Box");
    REQUIRE(shape_box.volumes.size() == 2);
    REQUIRE(shape_box.volumes[1]->is_negative_volume());
    CHECK(wipe_into_infill(*shape_box.volumes[0]));
    // A negative volume has no region, it gets no copy.
    CHECK_FALSE(wipe_into_infill(*shape_box.volumes[1]));

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);
}

TEST_CASE(
    "Legacy 3MF value of an option kept per part in 3.0 applies to the modifiers when all parts have it",
    "[config]"
)
{
    // As in PrusaSlicer 2.x, the modifiers have the value of the parts they modify when the parts
    // all have the same, their own or the object's.
    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-legacy-test-%%%%-%%%%");
    fs::create_directories(temp_dir);

    std::vector<std::pair<std::string, std::string>> insert;
    const int source{GENERATE(0, 1, 2, 3)};
    INFO("source " << source);
    switch (source) {
    case 0: // The object value only.
        insert = {{object_2_line, object_metadata("wipe_into_infill", "1")}};
        break;
    case 1: // The object value, and the same own value of a part.
        insert = {
            {object_2_line, object_metadata("wipe_into_infill", "1")},
            {part_2_2_line, volume_metadata("wipe_into_infill", "1")},
        };
        break;
    case 2: // The own values of the parts, no object value.
        insert = {
            {part_2_1_line, volume_metadata("wipe_into_infill", "1")},
            {part_2_2_line, volume_metadata("wipe_into_infill", "1")},
        };
        break;
    case 3: // The own values of the parts override the object value.
        insert = {
            {object_2_line, object_metadata("wipe_into_infill", "0")},
            {part_2_1_line, volume_metadata("wipe_into_infill", "1")},
            {part_2_2_line, volume_metadata("wipe_into_infill", "1")},
        };
        break;
    }
    const fs::path path{write_legacy_3mf_with_model_config(temp_dir / "object_values.3mf", insert)};

    Domain::Model model;
    Slic3rLegacy::LegacyObjectSettingsReport report;
    load_legacy_model(path, model, &report);
    for (const auto& volume : merged_object(model).volumes)
        CHECK(wipe_into_infill(*volume));
    CHECK(report.dropped.empty());
    CHECK(report.modifier_defaults.empty());

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);
}

TEST_CASE(
    "Legacy 3MF value of an option kept per part in 3.0 does not apply to the modifiers when one has its own",
    "[config]"
)
{
    // The parts agree, but a modifier has its own value. A modifier without its own value may
    // modify that modifier, so the value of the regions it modifies is not known: it keeps its
    // default, and the own value of the other modifier stays.
    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-legacy-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path path{write_legacy_3mf_with_model_config(
        temp_dir / "object_values.3mf",
        {
            {object_2_line, object_metadata("wipe_into_infill", "1")},
            {modifier_2_1_line, volume_metadata("wipe_into_infill", "0")},
        }
    )};

    Domain::Model model;
    Slic3rLegacy::LegacyObjectSettingsReport report;
    load_legacy_model(path, model, &report);
    const Domain::ModelObject& merged{merged_object(model)};
    CHECK(wipe_into_infill(*merged.volumes[0]));
    CHECK(wipe_into_infill(*merged.volumes[1]));
    CHECK_FALSE(wipe_into_infill(*merged.volumes[2]));
    CHECK_FALSE(wipe_into_infill(*merged.volumes[3]));
    REQUIRE(report.modifier_defaults.size() == 1);
    CHECK(report.modifier_defaults[0].name == "Merged");
    CHECK(report.modifier_defaults[0].keys == std::vector<std::string>{"wipe_into_infill"});

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);
}

// The infos shown when the project at `path` of a Prusa XL 5T is loaded.
static std::vector<std::string> legacy_project_infos(const fs::path& path)
{
    const Biz::Preset::IO::BundlePaths paths{
        Biz::Preset::IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})
    };
    InfoRecordingDialogProvider dialog_provider;
    {
        const Domain::Preset::Bundle bundle{Biz::Preset::IO::load_bundle(paths)};
        try {
            const Domain::Project project =
                Biz::FileLoadingLogic::load_file_as_project(path, bundle, &dialog_provider);
            CHECK(project.model().objects.size() == 2);
        } catch (const Loaded3MFException& exception) {
            FAIL(exception.issue.msg);
        }
    }
    boost::system::error_code cleanup_error;
    fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), cleanup_error);
    return dialog_provider.infos;
}

TEST_CASE("Legacy 3MF says which object settings PrusaSlicer 3.0 does not load", "[config]")
{
    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-legacy-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path path{write_legacy_3mf_with_model_config(
        temp_dir / "dropped.3mf",
        {
            {object_1_line, object_metadata("support_material_auto", "0")},
            {object_2_line,
             object_metadata("support_material_auto", "0")
                 + object_metadata("wipe_into_infill", "1")},
            {part_2_2_line, volume_metadata("wipe_into_infill", "0")},
        }
    )};
    const std::vector<std::string> infos{legacy_project_infos(path)};

    // The settings PrusaSlicer 3.0 has nowhere, then the settings a modifier does not get as the
    // parts have different values. wipe_into_infill is loaded into the parts.
    const std::string notice{
        "PrusaSlicer 3.0 has no place for these settings of objects of the PrusaSlicer 2.x project, so they are "
        "not loaded: \"Shape-Box\": support_material_auto; \"Merged\": support_material_auto. In PrusaSlicer "
        "2.x a modifier without its own value of these settings used the value of the part it modifies. The "
        "parts of these objects have different values, so such a modifier uses the default value; set it on "
        "the modifier if needed: \"Merged\": wipe_into_infill."
    };
    std::string all_infos;
    for (const std::string& info : infos)
        all_infos += info + "\n";
    INFO(all_infos);
    CHECK(std::ranges::count(infos, notice) == 1);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);
}

TEST_CASE(
    "Legacy 3MF without object settings that 3.0 does not load says nothing of them",
    "[config]"
)
{
    const std::vector<std::string> infos{
        legacy_project_infos(fs::path(TEST_DATA_DIR) / "fdm_roundtrip1.3mf")
    };
    for (const std::string& info : infos) {
        INFO(info);
        CHECK(info.find("PrusaSlicer 3.0 has no place for these settings") == std::string::npos);
        CHECK(info.find("a modifier without its own value") == std::string::npos);
    }
}

TEST_CASE("Legacy 3MF object options that 3.0 keeps per part only", "[config]")
{
    // Every option PrusaSlicer 2.x sets per object (its object, region and SLA object options)
    // either has a place in the object settings of PrusaSlicer 3.0, or only in the part settings,
    // where the 3MF loader puts the object value into each part. Others have no place in 3.0, the
    // loader lists them in a notice.
    const Domain::ObjectSettings object_settings;
    const Domain::SLAObjectSettings object_settings_sla;
    const Domain::VolumeSettings volume_settings;
    std::vector<std::string> keys;
    for (const std::vector<std::string>& class_keys :
         {Slic3rLegacy::PrintObjectConfig().keys(),
          Slic3rLegacy::PrintRegionConfig().keys(),
          Slic3rLegacy::SLAPrintObjectConfig().keys()})
        keys.insert(keys.end(), class_keys.begin(), class_keys.end());
    // An object option of PrusaSlicer 2.9.7 that the legacy parser reads, but its option classes
    // leave out.
    REQUIRE(Slic3rLegacy::print_config_def.has("support_material_auto"));
    keys.push_back("support_material_auto");
    std::vector<std::string> per_part_only;
    std::vector<std::string> nowhere;
    for (const std::string& key : keys) {
        if (object_settings.find(key).item != nullptr
            || object_settings_sla.find(key).item != nullptr)
            continue;
        (volume_settings.find(key).item != nullptr ? per_part_only : nowhere).push_back(key);
    }
    CHECK(per_part_only == std::vector<std::string>{"wipe_into_infill"});
    CHECK(nowhere == std::vector<std::string>{"support_material_auto"});
}
}
