#include <iostream>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/Preset/IO/HwConfigLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"
#include "Slic3r/Biz/Yaml/Yaml.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <spdlog/sinks/ostream_sink.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

TEST_CASE("Preset Evaluator", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;
    namespace Yaml = Slic3r::Biz::Yaml;

    PresetLoader loader;
    try {
        const std::string path = Tests::get_datadir().string()
            + "/presets/prusa-research-fff/PrusaResearch";
        loader.load_dir(path);

    } catch (const Yaml::ParseError& e) {
        std::cout << e.what() << std::endl;
        FAIL();
    }

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 1,
        .features   = {},
        .tools      = {
            {.features = {
                 std::make_pair("nozzle_diameter", FeatureValue{0.4}),
                 std::make_pair("nozzle_high_flow", FeatureValue{false}),
             }}
        }
    };

    auto printer_presets = eval.evaluate(hw_config);
    auto printer_preset  = printer_presets[0];
    // REQUIRE(printer_preset.preset.values.empty() == false);
    auto values = std::get<Slic3r::Domain::PrinterSettings>(printer_preset.preset.values);
    REQUIRE(values.find("single_extruder_multi_material").item->value().get<bool>() == false);

    REQUIRE(printer_preset.prints.empty() == false);

    for (const auto& print_preset : printer_preset.prints) {
        REQUIRE(print_preset.tools.size() == hw_config.tool_count);
        REQUIRE(print_preset.materials.empty() == false);
        for (const auto& tool : print_preset.tools) {
            REQUIRE(tool.empty() == false);
        }
    }
}

TEST_CASE("Material cache produces same results as uncached evaluation", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;
    namespace Yaml = Slic3r::Biz::Yaml;

    PresetLoader loader;
    try {
        const std::string path = Tests::get_datadir().string()
            + "/presets/prusa-research-fff/PrusaResearch";
        loader.load_dir(path);
    } catch (const Yaml::ParseError& e) {
        std::cout << e.what() << std::endl;
        FAIL();
    }

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    // Multi-tool config where all tools share the same id/features.
    // This exercises the material cache — tools after the first reuse cached results.
    HwToolConfig tool_04 = {
        .id = "0.4",
        .features = {
            std::make_pair("nozzle_diameter", FeatureValue{0.4}),
            std::make_pair("nozzle_high_flow", FeatureValue{false}),
        }
    };

    HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 3,
        .features   = {},
        .tools      = {tool_04, tool_04, tool_04},
    };

    auto cached   = eval.evaluate(hw_config, /*use_material_cache=*/true);
    auto uncached = eval.evaluate(hw_config, /*use_material_cache=*/false);

    REQUIRE(cached.size() == uncached.size());

    for (size_t p = 0; p < cached.size(); ++p) {
        const auto& cp = cached[p];
        const auto& up = uncached[p];

        REQUIRE(cp.preset.has_same_values(up.preset));
        REQUIRE(cp.prints.size() == up.prints.size());

        for (size_t pr = 0; pr < cp.prints.size(); ++pr) {
            const auto& c_print = cp.prints[pr];
            const auto& u_print = uncached[p].prints[pr];

            REQUIRE(c_print.preset.has_same_values(u_print.preset));
            REQUIRE(c_print.tools.size() == u_print.tools.size());
            REQUIRE(c_print.materials.size() == u_print.materials.size());

            for (size_t t = 0; t < c_print.tools.size(); ++t) {
                REQUIRE(c_print.tools[t].size() == u_print.tools[t].size());
                for (size_t i = 0; i < c_print.tools[t].size(); ++i) {
                    REQUIRE(c_print.tools[t][i].preset.has_same_values(
                        u_print.tools[t][i].preset));
                }
            }

            for (size_t t = 0; t < c_print.materials.size(); ++t) {
                REQUIRE(c_print.materials[t].size() == u_print.materials[t].size());
                for (size_t i = 0; i < c_print.materials[t].size(); ++i) {
                    REQUIRE(c_print.materials[t][i].preset.has_same_values(
                        u_print.materials[t][i].preset));
                }
            }
        }
    }
}

TEST_CASE("Preset Eval feature propagation", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;
    using namespace Slic3r::Biz::Preset::IO;
    namespace Yaml = Slic3r::Biz::Yaml;

    PresetLoader loader;
    HwConfigLoader cfg_loader;
    VendorData vendor_data;
    try {
        const std::string path = Tests::get_datadir().string() + "/presets-extra/feature-prop";
        loader.load_dir(path);
        vendor_data = cfg_loader.load(path + "/vendor.yaml");
    } catch (const Yaml::ParseError& e) {
        std::cout << e.what() << std::endl;
        FAIL();
    }


    PresetEvaluator eval(loader.presets(), vendor_data.info);
    HwPrinterConfig hw_config = {
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {.model = "COREONE", .base_model = "COREONE"},
        .tool_count = 1,
        .features   = {},
        .tools      = {
                {.features = {
                    std::make_pair("nozzle_diameter", FeatureValue{0.4}),
                    std::make_pair("nozzle_high_flow", FeatureValue{false}),
                }}
        }
    };

    auto printer_presets = eval.evaluate(hw_config);
    REQUIRE(printer_presets.size() == 2);

    //  printer_no_feat
    //      print_no_feat: filament_no_req, filament_forb_printer_feat, filament_forb_print_feat
    //  printer_with_feat
    //      print_feat: filament_no_req, filament_req_printer_feat, filament_req_print_feat
    struct ExpectedResultKey
    {
        const std::string_view printer;
        const std::string_view print;

        bool operator<(const ExpectedResultKey& rhs) const
        {
            return printer < rhs.printer || (printer == rhs.printer && print < rhs.print);
        }
    };

    struct ExpectedResult
    {
        std::vector<std::string_view> materials;
    };

    std::map<ExpectedResultKey, ExpectedResult> expected_results = {
        {ExpectedResultKey{"printer_no_feat", "print_no_feat"},
         ExpectedResult{
             {"filament_no_req", "filament_forb_printer_feat", "filament_forb_print_feat"}
         }},
        {ExpectedResultKey{"printer_with_feat", "print_feat"},
         ExpectedResult{
             {"filament_no_req", "filament_req_printer_feat", "filament_req_print_feat"}
         }},
        {ExpectedResultKey{"printer_with_feat", "print_no_feat"},
         ExpectedResult{
             {"filament_no_req", "filament_req_printer_feat", "filament_forb_print_feat"}
         }}
    };
    for (const auto& printer : printer_presets) {
        for (const auto& print : printer.prints) {
            auto it = expected_results.find({printer.preset.id, print.preset.id});
            INFO("Printer: "  << printer.preset.id << " Print: " << print.preset.id);
            REQUIRE(it != expected_results.end());
            for (const auto& exp_mat_id : it->second.materials) {
                INFO(exp_mat_id);
                REQUIRE(
                    std::ranges::any_of(
                        print.materials.at(0),
                        [&exp_mat_id](const auto& mat) { return mat.preset.id == exp_mat_id; }
                    )
                );
            }
        }
    }
}

namespace {
/**
 * @brief Loads the test profiles of @p bundle like a vendor bundle would be loaded, with every
 * occurrence of @p value replaced by @p replacement and without the files for which @p skip
 * returns true.
 * @return The loader and the number of replaced occurrences.
 */
std::pair<Slic3r::Biz::Preset::IO::PresetLoader, std::size_t> load_test_profiles(
    const std::string& value,
    const std::string& replacement,
    const std::function<bool(const std::string& file_name)>& skip = {},
    const std::string& bundle = "presets/prusa-research-fff/PrusaResearch"
)
{
    namespace fs = boost::filesystem;

    Slic3r::Biz::Preset::IO::PresetLoader loader;
    const fs::path dir{Tests::get_datadir() / bundle};
    std::size_t replaced{0};
    for (const fs::directory_entry& entry : fs::directory_iterator{dir}) {
        const fs::path& path{entry.path()};
        if (path.extension() != ".yaml"
            || path.filename() == "vendor.yaml"
            || (skip && skip(path.filename().string())))
        {
            continue;
        }
        boost::nowide::ifstream file{path.string()};
        REQUIRE(bool(file));
        std::stringstream content;
        content << file.rdbuf();
        std::string yaml{content.str()};
        for (std::size_t position{yaml.find(value)};
             !value.empty() && position != std::string::npos;
             position = yaml.find(value, position + replacement.size()))
        {
            yaml.replace(position, value.size(), replacement);
            ++replaced;
        }
        loader.load_from_string(yaml);
    }
    return {std::move(loader), replaced};
}

const Slic3r::Domain::Preset::HwPrinterConfig coreone_hw_config{
    .technology = Slic3r::Domain::PrinterTechnology::FFF,
    .model      = {.model = "COREONE", .base_model = "COREONE"},
    .tool_count = 1,
    .features   = {},
    .tools =
        {{.features = {
              std::make_pair("nozzle_diameter", Slic3r::Domain::Preset::FeatureValue{0.4}),
              std::make_pair("nozzle_high_flow", Slic3r::Domain::Preset::FeatureValue{false}),
          }}}
};

/**
 * @brief Whether @p issues has an issue of the item @p key whose message starts with
 * @p message.
 */
bool has_value_issue(
    const std::vector<Slic3r::Biz::Preset::PresetValueIssue>& issues,
    const std::string& key,
    const std::string& message
)
{
    return std::ranges::any_of(
        issues,
        [&](const Slic3r::Biz::Preset::PresetValueIssue& issue)
        { return issue.key == key && issue.message.starts_with(message); }
    );
}

/**
 * @brief Collects the log lines of the default logger at the info level while it lives; the other
 * sinks get only critical lines meanwhile.
 */
class LogCapture
{
public:
    LogCapture() :
        m_sink(std::make_shared<spdlog::sinks::ostream_sink_mt>(m_output)),
        m_level(spdlog::default_logger()->level())
    {
        for (const spdlog::sink_ptr& sink : spdlog::default_logger()->sinks()) {
            m_sink_levels.emplace_back(sink, sink->level());
            sink->set_level(spdlog::level::critical);
        }
        spdlog::default_logger()->sinks().push_back(m_sink);
        spdlog::default_logger()->set_level(spdlog::level::info);
    }

    ~LogCapture()
    {
        auto& sinks{spdlog::default_logger()->sinks()};
        sinks.erase(std::remove(sinks.begin(), sinks.end(), m_sink), sinks.end());
        for (const auto& [sink, level] : m_sink_levels) {
            sink->set_level(level);
        }
        spdlog::default_logger()->set_level(m_level);
    }

    LogCapture(const LogCapture&)            = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    std::string text()
    {
        spdlog::default_logger()->flush();
        return m_output.str();
    }

private:
    std::ostringstream m_output;
    std::shared_ptr<spdlog::sinks::ostream_sink_mt> m_sink;
    spdlog::level::level_enum m_level;
    std::vector<std::pair<spdlog::sink_ptr, spdlog::level::level_enum>> m_sink_levels;
};

} // namespace

TEST_CASE("Preset Evaluator skips an unknown enum value of a profile", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // Profiles are updated independently of the application, so a profile may contain a value
    // which this version does not know, e.g. a value of a newer version of an enum.
    const auto [loader, replaced] = load_test_profiles(
        "  arc_fitting: emit_center\n",
        "  arc_fitting: emit_from_a_newer_profile\n"
    );
    REQUIRE(replaced > 0);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    forget_preset_value_issues();
    LogCapture log;
    const auto printer_presets = eval.evaluate(coreone_hw_config);
    REQUIRE_FALSE(printer_presets.empty());
    for (const auto& printer_preset : printer_presets) {
        REQUIRE_FALSE(printer_preset.prints.empty());
        for (const auto& print_preset : printer_preset.prints) {
            const auto& print_values{
                std::get<Slic3r::Domain::PrintSettings>(print_preset.preset.values)
            };
            // The value which could not be used is left at its default.
            CHECK(
                print_values.find("arc_fitting")
                    .item->value()
                    .get<Slic3r::Domain::EnumWrapper>()
                    .get_string()
                == "disabled"
            );
        }
    }
    // The application tells the user about it, without the accepted values, which can be many.
    const std::vector<PresetValueIssue> issues{take_new_preset_value_issues()};
    CHECK(has_value_issue(issues, "arc_fitting", "unknown value 'emit_from_a_newer_profile'"));
    for (const PresetValueIssue& issue : issues) {
        CHECK(issue.message.find("accepted") == std::string::npos);
    }
    // The log has them.
    const std::string lines{log.text()};
    INFO(lines);
    CHECK(
        lines.find(
            "Invalid value of item arc_fitting: unknown value 'emit_from_a_newer_profile', "
            "accepted values are: disabled, emit_center"
        )
        != std::string::npos
    );
}

TEST_CASE("Preset Evaluator ignores the removed post_process of a profile", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // A user preset or a profile of PrusaSlicer 2.x may still have post-processing scripts; they
    // are not supported by PrusaSlicer 3.0 (spec E06, 6.3).
    LogCapture log;
    const auto [loader, replaced] = load_test_profiles(
        "  arc_fitting: emit_center\n",
        "  arc_fitting: emit_center\n  post_process: /usr/local/bin/script.py\n"
    );
    REQUIRE(replaced > 0);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    const auto printer_presets = eval.evaluate(coreone_hw_config);
    REQUIRE_FALSE(printer_presets.empty());
    for (const auto& printer_preset : printer_presets) {
        REQUIRE_FALSE(printer_preset.prints.empty());
        for (const auto& print_preset : printer_preset.prints) {
            const auto& print_values{
                std::get<Slic3r::Domain::PrintSettings>(print_preset.preset.values)
            };
            // The other values of the preset are used.
            CHECK(
                print_values.find("arc_fitting")
                    .item->value()
                    .get<Slic3r::Domain::EnumWrapper>()
                    .get_string()
                == "emit_center"
            );
            CHECK(print_values.find("post_process").item == nullptr);
        }
    }
    const std::string lines{log.text()};
    INFO(lines);
    CHECK(lines.find("The removed option post_process is ignored") != std::string::npos);
    // Not an error (the test profiles have other keys that are invalid for some settings).
    CHECK(lines.find("Invalid key post_process") == std::string::npos);
}

TEST_CASE("Preset Evaluator keeps the default of an empty extruder offset of a profile", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // The extruder offset has a value per tool, an empty list has no value to repeat. The YAML
    // loader reads "extruder_offset: []" as an empty list of the first sequence type, Bools.
    const auto [loader, replaced] = load_test_profiles("", "");
    PresetCollection presets{loader.presets()};
    std::size_t emptied{0};
    for (RootPresetNode& printer : presets.at(PresetKind::FdmPrinter)) {
        for (PresetNode& variant : printer.variants) {
            if (variant.name == "Prusa CORE One") {
                variant.values["extruder_offset"] = Bools{};
                ++emptied;
            }
        }
    }
    REQUIRE(emptied == 1);

    VendorInfo vendor_info;
    PresetEvaluator eval(presets, vendor_info);

    PresetEvaluator::EvaluatedPrinterPresets printer_presets;
    REQUIRE_NOTHROW(printer_presets = eval.evaluate(coreone_hw_config));
    REQUIRE(printer_presets.size() == 1);
    const auto& printer_values{
        std::get<Slic3r::Domain::PrinterSettings>(printer_presets.front().preset.values)
    };
    CHECK(
        printer_values.find("extruder_offset").item->get<std::vector<Slic3r::Domain::Vec2d>>()
        == std::vector{Slic3r::Domain::Vec2d{0, 0}}
    );
    CHECK_FALSE(printer_presets.front().prints.empty());
}

TEST_CASE("Preset Evaluator offers no print of a bundle without some kind of presets", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // A vendor bundle may lack the tool print or the material presets, then no print preset
    // can be used.
    const std::string missing_prefix =
        GENERATE(std::string{"preset-tool-"}, std::string{"preset-filament-"});
    INFO(missing_prefix);
    const auto [loader, replaced] = load_test_profiles(
        "",
        "",
        [&missing_prefix](const std::string& file_name)
        { return file_name.starts_with(missing_prefix); }
    );

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);

    PresetEvaluator::EvaluatedPrinterPresets printer_presets;
    REQUIRE_NOTHROW(printer_presets = eval.evaluate(coreone_hw_config));
    REQUIRE_FALSE(printer_presets.empty());
    for (const auto& printer_preset : printer_presets) {
        CHECK(printer_preset.prints.empty());
    }
}

TEST_CASE("Preset Evaluator keeps a fractional layer time of a filament", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // A value of a fractional layer time was truncated to an integer, 0.8 s to 0 s, which
    // disabled the slowdown instead of shortening it. An integral value of an older profile must
    // still be read unchanged.
    const auto [slowdown_text, fan_text, slowdown, fan] = GENERATE(
        std::make_tuple(std::string{"0.8"}, std::string{"2.5"}, 0.8, 2.5),
        std::make_tuple(std::string{"'0.8'"}, std::string{"'2.5'"}, 0.8, 2.5),
        std::make_tuple(std::string{"'5'"}, std::string{"60"}, 5.0, 60.0)
    );
    INFO("slowdown_below_layer_time: " << slowdown_text << ", fan_below_layer_time: " << fan_text);

    const std::regex slowdown_regex{"slowdown_below_layer_time: '?[0-9]+'?"};
    const std::regex fan_regex{"fan_below_layer_time: '?[0-9]+'?"};
    Slic3r::Biz::Preset::IO::PresetLoader loader;
    const boost::filesystem::path dir{
        Tests::get_datadir() / "presets/prusa-research-fff/PrusaResearch"
    };
    std::size_t replaced{0};
    for (const boost::filesystem::directory_entry& entry :
         boost::filesystem::directory_iterator{dir})
    {
        const boost::filesystem::path& path{entry.path()};
        if (path.extension() != ".yaml" || path.filename() == "vendor.yaml") {
            continue;
        }
        boost::nowide::ifstream file{path.string()};
        REQUIRE(bool(file));
        std::stringstream content;
        content << file.rdbuf();
        const std::string original{content.str()};
        std::string yaml{std::regex_replace(
            original,
            slowdown_regex,
            "slowdown_below_layer_time: " + slowdown_text
        )};
        yaml = std::regex_replace(yaml, fan_regex, "fan_below_layer_time: " + fan_text);
        replaced += yaml != original;
        loader.load_from_string(yaml);
    }
    REQUIRE(replaced > 0);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    const auto printer_presets = eval.evaluate(coreone_hw_config);
    REQUIRE_FALSE(printer_presets.empty());

    // The value as a number, whether the item holds an integer or a floating point number.
    const auto number = [](const Slic3r::Domain::ConfigItem& item)
    { return item.holds_alternative<int>() ? double(item.get<int>()) : item.get<double>(); };
    std::size_t checked{0};
    for (const auto& printer_preset : printer_presets) {
        for (const auto& print_preset : printer_preset.prints) {
            for (const auto& tool_materials : print_preset.materials) {
                for (const auto& material : tool_materials) {
                    INFO(material.preset.id);
                    const auto& values{
                        std::get<Slic3r::Domain::FilamentSettings>(material.preset.values)
                    };
                    const Slic3r::Domain::ConfigItem* slowdown_item{
                        values.find("slowdown_below_layer_time").item
                    };
                    const Slic3r::Domain::ConfigItem* fan_item{
                        values.find("fan_below_layer_time").item
                    };
                    REQUIRE(slowdown_item != nullptr);
                    REQUIRE(fan_item != nullptr);
                    CHECK(number(*slowdown_item) == Catch::Approx(slowdown));
                    CHECK(number(*fan_item) == Catch::Approx(fan));
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 0);
}

namespace {

/**
 * @brief A value of a profile which the item of its key cannot hold and the error it causes.
 */
struct InvalidNumberCase
{
    std::string value;
    std::string replacement;
    std::string key;
    std::string message;
};

std::string invalid_number_message(const InvalidNumberCase& c)
{
    return "Invalid value of item " + c.key + ": " + c.message;
}

} // namespace

TEST_CASE(
    "Preset Evaluator rejects a number which an int or bool item of a print cannot hold",
    "[preset]"
)
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // A number of a profile is read as a floating point number. It was cast to an int or bool
    // item, which dropped the fraction (2.7 to 2), took any number but 0 as true (0.5) and was
    // undefined behaviour out of the range of int (1e12). Such a value is an error which names
    // the item and the value; the item keeps its default and the other values are used.
    const InvalidNumberCase c = GENERATE(
        values<InvalidNumberCase>({
            {"  solid_infill_every_layers: 0\n",
             "  solid_infill_every_layers: 2.7\n",
             "solid_infill_every_layers",
             "2.7 is not a whole number"},
            {"  standby_temperature_delta: '-110'\n",
             "  standby_temperature_delta: -0.5\n",
             "standby_temperature_delta",
             "-0.5 is not a whole number"},
            {"  solid_infill_every_layers: 0\n",
             "  solid_infill_every_layers: 1e12\n",
             "solid_infill_every_layers",
             "1000000000000 is out of the range of a whole number, -2147483648 to 2147483647"},
            {"  solid_infill_every_layers: 0\n",
             "  solid_infill_every_layers: -3e9\n",
             "solid_infill_every_layers",
             "-3000000000 is out of the range of a whole number, -2147483648 to 2147483647"},
            {"  solid_infill_every_layers: 0\n",
             "  solid_infill_every_layers: nan\n",
             "solid_infill_every_layers",
             "nan is not a whole number"},
            {"  solid_infill_every_layers: 0\n",
             "  solid_infill_every_layers: inf\n",
             "solid_infill_every_layers",
             "inf is not a whole number"},
            {"  thin_walls: 0\n",
             "  thin_walls: 0.5\n",
             "thin_walls",
             "0.5 is not a boolean value, use true or false"},
            {"  thin_walls: 0\n",
             "  thin_walls: 2\n",
             "thin_walls",
             "2 is not a boolean value, use true or false"},
        })
    );
    INFO(c.replacement);

    LogCapture log;
    const auto [loader, replaced] = load_test_profiles(c.value, c.replacement);
    REQUIRE(replaced == 1);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    forget_preset_value_issues();
    const auto printer_presets = eval.evaluate(coreone_hw_config);

    const Slic3r::Domain::PrintSettings defaults;
    REQUIRE_FALSE(printer_presets.empty());
    for (const auto& printer_preset : printer_presets) {
        REQUIRE_FALSE(printer_preset.prints.empty());
        for (const auto& print_preset : printer_preset.prints) {
            const auto& print_values{
                std::get<Slic3r::Domain::PrintSettings>(print_preset.preset.values)
            };
            CHECK(print_values.find(c.key).item->value() == defaults.find(c.key).item->value());
            // The other values of the preset are used.
            CHECK(
                print_values.find("arc_fitting")
                    .item->value()
                    .get<Slic3r::Domain::EnumWrapper>()
                    .get_string()
                == "emit_center"
            );
        }
    }
    const std::string lines{log.text()};
    INFO(lines);
    // The line names the preset, so that a user of the CLI knows which one to fix.
    CHECK(lines.find(invalid_number_message(c) + " (preset '") != std::string::npos);
    // The application tells the user about it.
    CHECK(has_value_issue(take_new_preset_value_issues(), c.key, c.message));
}

TEST_CASE("Preset Evaluator reads a whole number of an int or bool item of a print", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // A whole number written as a floating point number is exact, 1 and 0 are a bool value.
    LogCapture log;
    const auto [loader, replaced] = load_test_profiles(
        "  solid_infill_every_layers: 0\n",
        "  solid_infill_every_layers: '3.0'\n"
    );
    REQUIRE(replaced == 1);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    const auto printer_presets = eval.evaluate(coreone_hw_config);
    REQUIRE_FALSE(printer_presets.empty());
    for (const auto& printer_preset : printer_presets) {
        REQUIRE_FALSE(printer_preset.prints.empty());
        for (const auto& print_preset : printer_preset.prints) {
            const auto& print_values{
                std::get<Slic3r::Domain::PrintSettings>(print_preset.preset.values)
            };
            CHECK(print_values.find("solid_infill_every_layers").item->get<int>() == 3);
            CHECK(print_values.find("standby_temperature_delta").item->get<int>() == -110);
            CHECK_FALSE(print_values.find("thin_walls").item->get<bool>());
        }
    }
    const std::string lines{log.text()};
    INFO(lines);
    for (const std::string key :
         {"solid_infill_every_layers", "standby_temperature_delta", "thin_walls"})
    {
        CHECK(lines.find("Invalid value of item " + key) == std::string::npos);
    }
}

TEST_CASE(
    "Preset Evaluator rejects a fractional number of an optional int item of a material",
    "[preset]"
)
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // 150.5 was truncated to 150. The item keeps its default, no idle temperature. The quotes
    // change nothing, a quoted number is read as a number too.
    LogCapture log;
    const auto [loader, replaced] =
        load_test_profiles("idle_temperature: '150'\n", "idle_temperature: '150.5'\n");
    REQUIRE(replaced > 0);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    forget_preset_value_issues();
    const auto printer_presets = eval.evaluate(coreone_hw_config);
    std::size_t checked{0};
    for (const auto& printer_preset : printer_presets) {
        for (const auto& print_preset : printer_preset.prints) {
            for (const auto& tool_materials : print_preset.materials) {
                for (const auto& material : tool_materials) {
                    INFO(material.preset.id);
                    const auto& values{
                        std::get<Slic3r::Domain::FilamentSettings>(material.preset.values)
                    };
                    CHECK(
                        values.find("idle_temperature").item->get<std::optional<int>>()
                        != std::optional<int>{150}
                    );
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 0);
    const std::string lines{log.text()};
    INFO(lines);
    CHECK(
        lines.find("Invalid value of item idle_temperature: 150.5 is not a whole number")
        != std::string::npos
    );
    CHECK(has_value_issue(
        take_new_preset_value_issues(),
        "idle_temperature",
        "150.5 is not a whole number"
    ));
}

TEST_CASE(
    "Preset Evaluator rejects a number which a vector of an SLA material cannot hold",
    "[preset]"
)
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // The vector variants used the same cast: [2.0, 2.5] became [2, 2], [0.0, 0.5] became
    // [false, true]. The whole value is rejected, the item keeps its default.
    const InvalidNumberCase c = GENERATE(
        values<InvalidNumberCase>({
            {"tilt_down_cycles: [1.0, 1.0]\n",
             "tilt_down_cycles: [2.0, 2.5]\n",
             "tilt_down_cycles",
             "2.5 is not a whole number (value 2 of 2)"},
            {"use_tilt: [1.0, 1.0]\n",
             "use_tilt: [0.0, 0.5]\n",
             "use_tilt",
             "0.5 is not a boolean value, use true or false (value 2 of 2)"},
        })
    );
    INFO(c.replacement);

    const HwPrinterConfig sl1s_hw_config{
        .technology = Slic3r::Domain::PrinterTechnology::SLA,
        .model      = {.model = "SL1S", .base_model = "SL1S"},
        .tool_count = 1,
        .features   = {},
        .tools      = {{}}
    };

    LogCapture log;
    const auto [loader, replaced] = load_test_profiles(
        c.value,
        c.replacement,
        {},
        "presets/prusa-research-sla/PrusaResearchSLA"
    );
    REQUIRE(replaced > 0);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    forget_preset_value_issues();
    const auto printer_presets = eval.evaluate(sl1s_hw_config);

    const Slic3r::Domain::SLAMaterialSettings defaults;
    std::size_t checked{0};
    for (const auto& printer_preset : printer_presets) {
        for (const auto& print_preset : printer_preset.prints) {
            for (const auto& tool_materials : print_preset.materials) {
                for (const auto& material : tool_materials) {
                    INFO(material.preset.id);
                    const auto& values{
                        std::get<Slic3r::Domain::SLAMaterialSettings>(material.preset.values)
                    };
                    CHECK(values.find(c.key).item->value() == defaults.find(c.key).item->value());
                    ++checked;
                }
            }
        }
    }
    CHECK(checked > 0);
    const std::string lines{log.text()};
    INFO(lines);
    // The line names the preset, so that a user of the CLI knows which one to fix.
    CHECK(lines.find(invalid_number_message(c) + " (preset '") != std::string::npos);
    // The application tells the user about it.
    CHECK(has_value_issue(take_new_preset_value_issues(), c.key, c.message));
}

TEST_CASE("Preset Evaluator reports a value issue once per run", "[preset]")
{
    using namespace Slic3r::Domain::Preset;
    using namespace Slic3r::Biz::Preset;

    // Every evaluation of a preset finds the issue again, e.g. for each printer configuration.
    // The user is told once.
    const auto [loader, replaced] = load_test_profiles(
        "  solid_infill_every_layers: 0\n",
        "  solid_infill_every_layers: 4.5\n"
    );
    REQUIRE(replaced == 1);

    VendorInfo vendor_info;
    PresetEvaluator eval(loader.presets(), vendor_info);
    forget_preset_value_issues();
    LogCapture log;
    eval.evaluate(coreone_hw_config);
    const std::vector<PresetValueIssue> issues{take_new_preset_value_issues()};
    CHECK(has_value_issue(issues, "solid_infill_every_layers", "4.5 is not a whole number"));
    // Once per preset.
    for (const PresetValueIssue& issue : issues) {
        INFO(issue.preset << ": " << issue.key << ": " << issue.message);
        CHECK(std::ranges::count(issues, issue) == 1);
    }

    eval.evaluate(coreone_hw_config);
    CHECK_FALSE(has_value_issue(
        take_new_preset_value_issues(),
        "solid_infill_every_layers",
        "4.5 is not a whole number"
    ));
    // The error line too is logged once per preset, not for every evaluation.
    const std::string lines{log.text()};
    INFO(lines);
    const std::string line{
        "Invalid value of item solid_infill_every_layers: 4.5 is not a whole number"
    };
    std::size_t logged{0};
    std::size_t position{lines.find(line)};
    while (position != std::string::npos) {
        ++logged;
        position = lines.find(line, position + line.size());
    }
    CHECK(logged == issues.size());

    // Forgotten issues are reported again.
    forget_preset_value_issues();
    eval.evaluate(coreone_hw_config);
    CHECK(has_value_issue(
        take_new_preset_value_issues(),
        "solid_infill_every_layers",
        "4.5 is not a whole number"
    ));
}

TEST_CASE("Preset value issues are described by item, sorted and within a limit", "[preset]")
{
    using namespace Slic3r::Biz::Preset;

    const std::vector<PresetValueIssue> issues{
        {.preset = "Print D", .key = "thin_walls", .message = "0.5 is not a boolean value"},
        {.preset = "Print C", .key = "perimeters", .message = "2.7 is not a whole number"},
        {.preset = "Print A", .key = "perimeters", .message = "2.7 is not a whole number"},
        {.preset = "Print E", .key = "perimeters", .message = "2.7 is not a whole number"},
        {.preset = "Print B", .key = "perimeters", .message = "2.7 is not a whole number"},
        {.preset = "Print A", .key = "arc_fitting", .message = "unknown value 'x'"},
        {.preset = "Print A", .key = "perimeters", .message = "-1.5 is not a whole number"},
    };

    // One line per item and message, the presets of a value of a common preset share it.
    const PresetValueIssueLines all = describe_preset_value_issues(issues, 10);
    CHECK(
        all.lines
        == std::vector<std::string>{
            "arc_fitting: unknown value 'x' (Print A)",
            "perimeters: -1.5 is not a whole number (Print A)",
            "perimeters: 2.7 is not a whole number (Print A, Print B, Print C and 1 more)",
            "thin_walls: 0.5 is not a boolean value (Print D)",
        }
    );
    CHECK(all.omitted == 0);

    // The order of the issues does not matter.
    std::vector<PresetValueIssue> reversed{issues.rbegin(), issues.rend()};
    CHECK(describe_preset_value_issues(reversed, 10).lines == all.lines);

    // Over the limit the lines are counted.
    const PresetValueIssueLines limited = describe_preset_value_issues(issues, 2);
    CHECK(limited.lines == std::vector<std::string>{all.lines[0], all.lines[1]});
    CHECK(limited.omitted == 2);

    CHECK(describe_preset_value_issues({}, 10).lines.empty());
}

TEST_CASE("Preset Evaluator finds no value issue in the profiles of the application", "[preset]")
{
    namespace fs = boost::filesystem;
    using namespace Slic3r::Biz::Preset;

    // Every value of the shipped profiles is used: a value which is not would be shown to every
    // user at start. The application evaluates a printer configuration of each printer template of
    // each vendor at the first start.
    const IO::BundlePaths paths{IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})};
    const Slic3r::Domain::Preset::Bundle bundle{IO::load_bundle(paths)};
    forget_preset_value_issues();
    const HwConfigEvaluator config_eval;
    std::size_t evaluated{0};
    for (const auto& [vendor_id, vendor_bundle] : bundle.vendor_bundles) {
        const PresetEvaluator eval(vendor_bundle.presets, vendor_bundle.vendor_data.info);
        for (const auto& printer_template : vendor_bundle.vendor_data.printer_configs) {
            const Slic3r::Domain::Preset::HwPrinterConfig hw_config{
                config_eval.create_printer_config(printer_template, vendor_bundle.vendor_data)
            };
            INFO(vendor_id << ": " << hw_config.name);
            CHECK_NOTHROW(eval.evaluate(hw_config));
            ++evaluated;
        }
    }
    boost::system::error_code error;
    fs::remove_all(fs::path{paths.user_bundle_path}.parent_path(), error);

    CHECK(bundle.vendor_bundles.size() >= 2);
    CHECK(evaluated > 0);
    for (const PresetValueIssue& issue : take_new_preset_value_issues()) {
        FAIL_CHECK(issue.preset << ": " << issue.key << ": " << issue.message);
    }
}
