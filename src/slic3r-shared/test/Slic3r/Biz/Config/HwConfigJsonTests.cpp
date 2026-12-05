#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "Slic3r/Biz/Config/HwConfigJson.hpp" // IWYU pragma: keep
#include <iostream>
#include <magic_enum/magic_enum.hpp>
#include <nlohmann/json.hpp>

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
            {{{1, 2},
              HwFeederConfig{
                  .id = {"feeder1id"},
                  .type = FeederType::MMU,
                  .model = {"model1", "base_model1"},
                  .slot_count = 3,
                  .features =
                      {
                          {"my", FeatureValue{2.1}},
                      },
              }},
             {{2, 4},
              HwFeederConfig{
                  .id = {"feeder2id"},
                  .type = FeederType::Manual,
                  .model = {"model2", "base_model2"},
                  .slot_count = 2,
                  .features =
                      {
                          {"theirs", FeatureValue{false}},
                      },
              }}},
        .materials = {
            {{5, 6},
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
} // namespace

TEST_CASE("HwPrinterConfig json roundtrip", "[HwPrinterConfigRoundtrip]")
{
    const HwPrinterConfig config{make_fff_config()};

    ordered_json json = config;
    const auto result{load_hw_config(json)};

    INFO((result.has_value() ? "" : result.error()));
    CHECK(result.has_value());
}

TEST_CASE("HwPrinterConfig json with inconsistent tools is rejected", "[HwPrinterConfigRoundtrip]")
{
    ordered_json json = make_fff_config();
    ordered_json& tools = json.at("tools");
    REQUIRE(load_hw_config(json).has_value());

    // Project files and physical printers are written by other applications or edited by hand.
    const std::string inconsistency = GENERATE(
        std::string{"tool address over the tool count"},
        std::string{"tool without nozzle diameter"},
        std::string{"no tool"},
        std::string{"feeder without slots"},
        std::string{"feeder of a missing tool"},
        std::string{"zero legacy material address"}
    );
    INFO(inconsistency);
    if (inconsistency == "tool address over the tool count") {
        tools["5"] = tools.at("2");
        tools.erase("2");
    } else if (inconsistency == "tool without nozzle diameter") {
        tools.at("0").at("features").erase("nozzle_diameter");
    } else if (inconsistency == "no tool") {
        json["tool_count"] = 0;
        tools = ordered_json::object();
    } else if (inconsistency == "feeder without slots") {
        tools.at("1.2").at("feeder").at("slot_count") = 0;
    } else if (inconsistency == "feeder of a missing tool") {
        tools["7.1"] = tools.at("1.2");
    } else {
        // Addresses counted from 1 are converted to the ones counted from 0.
        tools["3"] = tools.at("0");
        tools.erase("0");
        tools["0.1"] = tools.at("5.6");
    }

    const auto result{load_hw_config(json)};
    CHECK_FALSE(result.has_value());
}

TEST_CASE("HwPrinterConfig json with addresses counted from 1 is loaded", "[HwPrinterConfigRoundtrip]")
{
    const HwPrinterConfig config{make_fff_config()};
    const ordered_json json = config;

    // Files written before the addresses were counted from 0.
    ordered_json legacy_json = json;
    ordered_json& legacy_tools = legacy_json.at("tools");
    legacy_tools = ordered_json::object();
    for (const auto& [key, value] : json.at("tools").items()) {
        const auto address{Slic3r::Domain::Preset::to_address(key)};
        REQUIRE(address.has_value());
        std::string legacy_key;
        for (const auto component : *address) {
            legacy_key += (legacy_key.empty() ? "" : ".") + std::to_string(component + 1);
        }
        legacy_tools[legacy_key] = value;
    }

    const auto result{load_hw_config(legacy_json)};
    INFO((result.has_value() ? "" : result.error()));
    REQUIRE(result.has_value());
    REQUIRE(result->feeders.size() == config.feeders.size());
    for (const auto& [address, feeder] : config.feeders) {
        CHECK(result->feeders.contains(address));
    }
    REQUIRE(result->materials.size() == config.materials.size());
    for (const auto& [address, material] : config.materials) {
        CHECK(result->materials.contains(address));
    }
    CHECK(result->material_slot_count() == config.material_slot_count());
}
