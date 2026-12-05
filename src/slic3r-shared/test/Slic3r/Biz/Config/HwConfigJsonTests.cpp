#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include "Slic3r/Biz/Config/HwConfigJson.hpp" // IWYU pragma: keep
#include <iostream>
#include <magic_enum/magic_enum.hpp>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

using nlohmann::ordered_json;
using Slic3r::Domain::PrinterTechnology;
using Slic3r::Domain::Preset::FeatureValue;
using Slic3r::Domain::Preset::FeederType;
using Slic3r::Domain::Preset::HwFeederConfig;
using Slic3r::Domain::Preset::MaterialConfig;
using Slic3r::Domain::Preset::HwPrinterConfig;
using Slic3r::Domain::Preset::HwToolConfig;
using Slic3r::Domain::Preset::HwToolConfigs;
using Slic3r::Biz::Config::load_hw_config;

namespace {
HwPrinterConfig make_fff_config()
{
    return HwPrinterConfig{
        .id = "id",
        .printer_id = "printer",
        .vendor_id = "vendor",
        .name = "name",
        .technology = PrinterTechnology::FFF,
        .model = {"model0", "base_model0"},
        .tool_count = 3,
        .features =
            {
                {"some", FeatureValue{10.0}},
                {"other", FeatureValue{false}},
            },
        .tools =
            {HwToolConfig{
                 .id       = "tool1id",
                 .features = {{"f1", FeatureValue{"v1"}}, {"nozzle_diameter", FeatureValue{0.4}}}
             },
             HwToolConfig{
                 .id       = "tool2id",
                 .features = {{"f2", FeatureValue{"v2"}}, {"nozzle_diameter", FeatureValue{0.6}}}
             },
             HwToolConfig{
                 .id       = "tool3id",
                 .features = {{"f3", FeatureValue{"v3"}}, {"nozzle_diameter", FeatureValue{0.4}}}
             }},
        .feeders =
            {{{1},
              HwFeederConfig{
                  .id = {"feeder1id"},
                  .type = FeederType::Manual,
                  .model = {"model1", "base_model1"},
                  .slot_count = 1,
                  .features =
                      {
                          {"my", FeatureValue{2.1}},
                      },
              }}},
        .materials = {
            {{2},
             MaterialConfig{
                 .id="Generic PLA",
                 .type="PLA",
                 .features = {
                     {"mat", FeatureValue{true}},
                 },
             }}
        }
    };
}

HwPrinterConfig make_mmu_config()
{
    HwPrinterConfig config{make_fff_config()};
    config.tool_count = 1;
    config.tools.resize(1);
    config.feeders = {
        {{0},
         HwFeederConfig{
             .id         = {"mmu"},
             .type       = FeederType::MMU,
             .model      = {"MMU3", "MMU3"},
             .slot_count = 5,
         }},
        {{0, 2},
         HwFeederConfig{
             .id         = {"manual"},
             .type       = FeederType::Manual,
             .model      = {"model2", "base_model2"},
             .slot_count = 2,
         }},
    };
    config.materials = {
        {{0, 0}, MaterialConfig{.id = "Generic PLA", .type = "PLA"}},
        {{0, 2, 1}, MaterialConfig{.id = "Generic PETG", .type = "PETG"}},
    };
    return config;
}
} // namespace

TEST_CASE("HwPrinterConfig json roundtrip", "[HwPrinterConfigRoundtrip]")
{
    const HwPrinterConfig config{GENERATE(make_fff_config(), make_mmu_config())};

    ordered_json json = config;
    const auto result{load_hw_config(json)};

    INFO((result.has_value() ? "" : result.error()));
    REQUIRE(result.has_value());
    CHECK(result->tools == config.tools);
    CHECK(result->feeders == config.feeders);
    CHECK(result->materials == config.materials);
}

TEST_CASE("HwPrinterConfig json with inconsistent tools is rejected", "[HwPrinterConfigRoundtrip]")
{
    ordered_json json   = make_mmu_config();
    ordered_json& tools = json.at("tools");
    REQUIRE(load_hw_config(json).has_value());

    // Project files and physical printers are written by other applications or edited by hand.
    const std::string inconsistency = GENERATE(
        std::string{"tool address over the tool count"},
        std::string{"duplicate tool address"},
        std::string{"tool without nozzle diameter"},
        std::string{"no tool"},
        std::string{"feeder without slots"},
        std::string{"feeder of too many slots"},
        std::string{"feeder of a missing tool"},
        std::string{"feeder not attached to a tool"},
        std::string{"feeder attached to a missing slot"},
        std::string{"several tools with a feeder of several slots"},
        std::string{"address out of range"},
        std::string{"address with other characters"},
        std::string{"zero address counted from 1"}
    );
    INFO(inconsistency);
    if (inconsistency == "tool address over the tool count") {
        tools["5"] = tools.at("0");
        tools.erase("0");
    } else if (inconsistency == "duplicate tool address") {
        json["tool_count"] = 2;
        tools["00"]        = tools.at("0");
    } else if (inconsistency == "tool without nozzle diameter") {
        tools.at("0").at("features").erase("nozzle_diameter");
    } else if (inconsistency == "no tool") {
        json["tool_count"] = 0;
        tools = ordered_json::object();
    } else if (inconsistency == "feeder without slots") {
        tools.at("0").at("feeder").at("slot_count") = 0;
    } else if (inconsistency == "feeder of too many slots") {
        tools.at("0").at("feeder").at("slot_count") = 257;
    } else if (inconsistency == "feeder of a missing tool") {
        tools["7"]["feeder"] = tools.at("0").at("feeder");
    } else if (inconsistency == "feeder not attached to a tool") {
        // The tool keeps its material slot, the feeder is unreachable.
        tools["0.1"]["feeder"] = tools.at("0").at("feeder");
        tools.at("0").erase("feeder");
    } else if (inconsistency == "feeder attached to a missing slot") {
        tools["0.5"]["feeder"] = tools.at("0.2").at("feeder");
    } else if (inconsistency == "several tools with a feeder of several slots") {
        json["tool_count"] = 2;
        tools["1"]         = tools.at("0");
        tools.at("1").erase("feeder");
    } else if (inconsistency == "address out of range") {
        tools["256"] = tools.at("0");
        tools.erase("0");
    } else if (inconsistency == "address with other characters") {
        tools["0x"] = tools.at("0");
        tools.erase("0");
    } else {
        // From 2025-09 to 2026-03 the addresses of tools and materials were counted from 1, the
        // material at "0.0" cannot be.
        json["technology"] = "FFF";
        tools["1"]         = tools.at("0");
        tools.erase("0");
    }

    std::optional<tl::expected<HwPrinterConfig, std::string>> result;
    REQUIRE_NOTHROW(result = load_hw_config(json));
    CHECK_FALSE(result->has_value());
}

TEST_CASE("HwPrinterConfig json with malformed nodes is rejected", "[HwPrinterConfigRoundtrip]")
{
    ordered_json json   = make_mmu_config();
    ordered_json& tools = json.at("tools");

    const std::string malformation = GENERATE(
        std::string{"unknown feeder type"},
        std::string{"tool features not an object"},
        std::string{"tool name not a string"},
        std::string{"material description not an object"},
        std::string{"material features not an object"}
    );
    INFO(malformation);
    if (malformation == "unknown feeder type") {
        tools.at("0").at("feeder").at("type") = "conveyor";
    } else if (malformation == "tool features not an object") {
        tools.at("0").at("features") = ordered_json::array();
    } else if (malformation == "tool name not a string") {
        tools.at("0").at("name") = 1;
    } else if (malformation == "material description not an object") {
        tools.at("0.0").at("material_package_instance") = "PLA";
    } else {
        tools.at("0.0").at("slicer_material").at("features") = 1;
    }

    std::optional<tl::expected<HwPrinterConfig, std::string>> result;
    REQUIRE_NOTHROW(result = load_hw_config(json));
    CHECK_FALSE(result->has_value());
}

namespace {
struct WrittenHwConfig
{
    // Version of the writer and the first application version which wrote it.
    std::string writer;
    std::string json;
};

// An MK4S with an MMU3 as written by every version of the writer of the hardware configuration
// (HwConfigJson.cpp), with the materials of the first and fourth slot.
const std::vector<WrittenHwConfig> WRITTEN_HW_CONFIGS{
    {"2025-07: separate feeders and materials, model objects",
     R"({
        "id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch", "name": "MK4S MMU3",
        "technology": "FFF", "model": {"base_model": "MK4", "model": "MK4S"}, "tool_count": 1,
        "features": {},
        "tools": [{"id": "nozzle04", "features": {"nozzle_diameter": 0.4}}],
        "feeders": {"0": {"id": "mmu3", "slot_count": 5, "type": "MMU",
            "model": {"base_model": "MMU3", "model": "MMU3"}, "features": {}}},
        "materials": null,
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2025-08: tools keyed by address, material objects",
     R"({
        "id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "name": "MK4S MMU3", "technology": "FFF",
        "model": "MK4S", "base_model": "MK4", "tool_count": 1, "features": {},
        "tools": {
            "0": {"type": "print_head", "id": "nozzle04", "features": {"nozzle_diameter": 0.4},
                "feeder": {"id": "mmu3", "slot_count": 5, "type": "MMU", "model": "MMU3",
                    "base_model": "MMU3", "features": {}},
                "material": {"id": "pla", "type": "PLA", "features": {},
                    "material_color": "#FF8000"}},
            "3": {"material": {"id": "petg", "type": "PETG", "features": {}}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2025-08: repo_version and tool names (3.0.0-alpha0)",
     R"({
        "id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "repo_version": "1.0.0", "name": "MK4S MMU3",
        "technology": "FFF", "model": "MK4S", "base_model": "MK4", "tool_count": 1,
        "features": {},
        "tools": {
            "0": {"type": "print_head", "id": "nozzle04", "name": "0.4 nozzle",
                "features": {"nozzle_diameter": 0.4},
                "feeder": {"id": "mmu3", "slot_count": 5, "type": "MMU", "model": "MMU3",
                    "base_model": "MMU3", "features": {}},
                "material": {"id": "pla", "type": "PLA", "features": {},
                    "material_color": "#FF8000"}},
            "3": {"material": {"id": "petg", "type": "PETG", "features": {}}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2025-09: tools and materials counted from 1, feeders from 0 (3.0.0-alpha2)",
     R"({
        "config_id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "repo_version": "1.0.0", "config_name": "MK4S MMU3",
        "technology": "FFF", "model": "MK4S", "base_model": "MK4", "tool_count": 1,
        "features": {},
        "tools": {
            "1": {"type": "print_head", "id": "nozzle04", "name": "0.4 nozzle",
                "features": {"nozzle_diameter": 0.4},
                "slicer_material": {"id": "pla", "type": "PLA",
                    "features": {"material_color": "#FF8000"}},
                "material": {"brand": "Prusament"}},
            "0": {"feeder": {"id": "mmu3", "slot_count": 5, "type": "MMU", "model": "MMU3",
                "base_model": "MMU3", "features": {}}},
            "4": {"slicer_material": {"id": "petg", "type": "PETG", "features": {}},
                "material": {}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2026-03: all addresses counted from 0",
     R"({
        "config_id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "repo_version": "1.0.0", "config_name": "MK4S MMU3",
        "technology": "FFF", "model": "MK4S", "base_model": "MK4", "tool_count": 1,
        "features": {},
        "tools": {
            "0": {"type": "print_head", "id": "nozzle04", "name": "0.4 nozzle",
                "features": {"nozzle_diameter": 0.4},
                "feeder": {"id": "mmu3", "slot_count": 5, "type": "MMU", "model": "MMU3",
                    "base_model": "MMU3", "features": {}},
                "slicer_material": {"id": "pla", "type": "PLA",
                    "features": {"material_color": "#FF8000"}},
                "material": {"brand": "Prusament"}},
            "3": {"slicer_material": {"id": "petg", "type": "PETG", "features": {}},
                "material": {}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2026-03: lower case enums, materials keyed by slot address (3.0.0-alpha7)",
     R"({
        "config_id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "repo_version": "1.0.0", "config_name": "MK4S MMU3",
        "technology": "fff", "model": "MK4S", "base_model": "MK4", "tool_count": 1,
        "features": {},
        "tools": {
            "0": {"type": "print_head", "id": "nozzle04", "name": "0.4 nozzle",
                "features": {"nozzle_diameter": 0.4},
                "feeder": {"id": "mmu3", "slot_count": 5, "type": "mmu", "model": "MMU3",
                    "base_model": "MMU3", "features": {}}},
            "0.0": {"slicer_material": {"id": "pla", "type": "PLA",
                    "features": {"material_color": "#FF8000"}},
                "material": {"brand": "Prusament"}},
            "0.3": {"slicer_material": {"id": "petg", "type": "PETG", "features": {}},
                "material": {}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2026-04: config_short_name (3.0.0-alpha8)",
     R"({
        "config_id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "repo_version": "1.0.0", "config_name": "MK4S MMU3",
        "config_short_name": "MK4S MMU3", "technology": "fff", "model": "MK4S",
        "base_model": "MK4", "tool_count": 1, "features": {},
        "tools": {
            "0": {"type": "print_head", "id": "nozzle04", "name": "0.4 nozzle",
                "features": {"nozzle_diameter": 0.4},
                "feeder": {"id": "mmu3", "slot_count": 5, "type": "mmu", "model": "MMU3",
                    "base_model": "MMU3", "features": {}}},
            "0.0": {"slicer_material": {"id": "pla", "type": "PLA",
                    "features": {"material_color": "#FF8000"}},
                "material": {"brand": "Prusament"}},
            "0.3": {"slicer_material": {"id": "petg", "type": "PETG", "features": {}},
                "material": {}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
    {"2026-06: material_package_instance (3.0.0-alpha9, current)",
     R"({
        "config_id": "cfg", "printer_id": "MK4S", "vendor_id": "PrusaResearch",
        "repo_id": "prusa-research-fff", "repo_version": "1.0.0", "config_name": "MK4S MMU3",
        "config_short_name": "MK4S MMU3", "technology": "fff", "model": "MK4S",
        "base_model": "MK4", "tool_count": 1, "features": {},
        "tools": {
            "0": {"type": "print_head", "id": "nozzle04", "name": "0.4 nozzle",
                "features": {"nozzle_diameter": 0.4},
                "feeder": {"id": "mmu3", "slot_count": 5, "type": "mmu", "model": "MMU3",
                    "base_model": "MMU3", "features": {}}},
            "0.0": {"slicer_material": {"id": "pla", "type": "PLA",
                    "features": {"material_color": "#FF8000"}},
                "material_package_instance": {"package": {"material": {"brand": "Prusament"}}}},
            "0.3": {"slicer_material": {"id": "petg", "type": "PETG", "features": {}},
                "material_package_instance": {}}
        },
        "sheet": {"id": "satin", "name": "Satin", "type": "satin", "features": {}}
    })"},
};
} // namespace

TEST_CASE("HwPrinterConfig json written by any version is loaded", "[HwPrinterConfigRoundtrip]")
{
    const WrittenHwConfig& written{GENERATE(from_range(WRITTEN_HW_CONFIGS))};
    INFO(written.writer);

    const auto result{load_hw_config(ordered_json::parse(written.json))};
    INFO((result.has_value() ? "" : result.error()));
    REQUIRE(result.has_value());

    CHECK(result->id == "cfg");
    CHECK(result->name == "MK4S MMU3");
    CHECK(result->short_name == "MK4S MMU3");
    CHECK(result->technology == PrinterTechnology::FFF);
    CHECK(result->model == Slic3r::Domain::Preset::HwModel{"MK4S", "MK4"});
    REQUIRE(result->tools.size() == 1);
    CHECK(result->tools[0].id == "nozzle04");
    CHECK(result->tools[0].features.at("nozzle_diameter") == FeatureValue{0.4});
    REQUIRE(result->feeders.size() == 1);
    REQUIRE(result->feeders.contains({0}));
    const HwFeederConfig& feeder{result->feeders.at({0})};
    CHECK(feeder.id == "mmu3");
    CHECK(feeder.type == FeederType::MMU);
    CHECK(feeder.slot_count == 5);
    CHECK(feeder.model == Slic3r::Domain::Preset::HwModel{"MMU3", "MMU3"});
    CHECK(result->material_slot_count() == 5);
    CHECK(result->sheet.id == "satin");

    if (written.writer.starts_with("2025-07")) {
        // The materials were not written yet.
        CHECK(result->materials.empty());
        return;
    }
    REQUIRE(result->materials.size() == 2);
    REQUIRE(result->materials.contains({0, 0}));
    REQUIRE(result->materials.contains({0, 3}));
    const MaterialConfig& pla{result->materials.at({0, 0})};
    CHECK(pla.id == "pla");
    CHECK(pla.type == "PLA");
    CHECK(pla.features.at("material_color") == FeatureValue{"#FF8000"});
    if (!written.writer.starts_with("2025-08")) {
        CHECK(pla.features.at("$.brand") == FeatureValue{"Prusament"});
    }
    CHECK(result->materials.at({0, 3}).id == "petg");
}
