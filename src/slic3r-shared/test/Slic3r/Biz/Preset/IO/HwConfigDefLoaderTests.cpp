#include <iostream>
#include <catch2/catch_test_macros.hpp>
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/Biz/Preset/IO/HwConfigLoader.hpp"
#include "Slic3r/Biz/Yaml/Yaml.hpp"

TEST_CASE("Load HW Config", "[preset]")
{
    using namespace Slic3r::Domain;
    using namespace Slic3r::Biz::Preset;
    namespace Yaml = Slic3r::Biz::Yaml;

    const std::string filename = Tests::get_datadir().string() + "/presets/hw-config.yaml";
    IO::HwConfigLoader loader;
    try {
        loader.load(filename);
    } catch (const Yaml::ParseError & e) {
        std::cout << e.what() << std::endl;
        FAIL_CHECK(e.what());
    }
    auto& result = loader.result();
    auto& fff_hw_defs = result.defs[PrinterTechnology::FFF];
    REQUIRE(fff_hw_defs.technology == PrinterTechnology::FFF);
    REQUIRE(fff_hw_defs.printers.size() == 2);
    REQUIRE(fff_hw_defs.tools.size() == 2);
    REQUIRE(fff_hw_defs.feeders.size() == 2);
    REQUIRE(result.printer_configs.size() == 4);
    REQUIRE(result.printer_configs[1].feeders.size() == 1);
    REQUIRE(result.printer_configs[1].feeders[0].address == std::vector<uint8_t>{0});
    REQUIRE(result.info.printer_families.empty());
}

TEST_CASE("Load HW Config order", "[preset]")
{
    using namespace Slic3r::Domain;
    using namespace Slic3r::Biz::Preset;
    namespace Yaml = Slic3r::Biz::Yaml;

    const std::string filename = Tests::get_datadir().string() + "/presets/hw-config-order.yaml";
    IO::HwConfigLoader loader;
    try {
        loader.load(filename);
    } catch (const Yaml::ParseError & e) {
        std::cout << e.what() << std::endl;
        FAIL_CHECK(e.what());
    }
    auto& result = loader.result();
    REQUIRE(result.info.printer_families.size() == 2);
    REQUIRE(result.info.printer_families[0].label == "M K 4");
    REQUIRE(result.info.printer_families[0].base_model == "MK4");
    REQUIRE(result.info.printer_families[0].printer_configs_order == std::vector<std::string>{"MK4S", "MK4S MMU3S"});
    REQUIRE(result.info.printer_families[1].label == "Core ONE");
    REQUIRE(result.info.printer_families[1].base_model == "C1");
    REQUIRE(result.info.printer_families[1].printer_configs_order == std::vector<std::string>{"C1", "C1 MMU3S"});
}

TEST_CASE("Load HW Config of a vendor without features", "[preset]")
{
    using namespace Slic3r::Domain;
    using namespace Slic3r::Biz::Preset;

    // `features` is optional in the vendor schema, like in every other document kind.
    const std::string filename = Tests::get_datadir().string() + "/presets/hw-config-vendor-without-features.yaml";

    SECTION("Full load")
    {
        IO::HwConfigLoader loader;
        REQUIRE_NOTHROW(loader.load(filename));
        const auto& result = loader.result();
        CHECK(result.info.id == "third-party-fff");
        CHECK(result.info.name == "Third Party FFF");
        CHECK(result.info.version == "1.0.0");
        CHECK(result.info.features.printer.empty());
        CHECK(result.info.features.tool.empty());
        CHECK(result.info.features.feeder.empty());
        CHECK(result.info.features.sheet.empty());
        CHECK(result.info.features.presets.material.empty());
        CHECK(result.defs.at(PrinterTechnology::FFF).printers.size() == 1);
        CHECK(result.defs.at(PrinterTechnology::FFF).tools.size() == 1);
        CHECK(result.defs.at(PrinterTechnology::FFF).sheets.size() == 1);
        REQUIRE(result.printer_configs.size() == 1);
        CHECK(result.printer_configs[0].tools.size() == 1);
    }

    SECTION("Vendor info only")
    {
        Slic3r::Domain::Preset::VendorInfo info;
        REQUIRE_NOTHROW(info = IO::HwConfigLoader::load_info_only(filename));
        CHECK(info.id == "third-party-fff");
        CHECK(info.version == "1.0.0");
        CHECK(info.features.printer.empty());
    }
}

TEST_CASE("Load the feeder type from the key of the vendor schema", "[preset]")
{
    using namespace Slic3r::Domain;
    using namespace Slic3r::Biz::Preset;
    using Slic3r::Domain::Preset::FeederType;
    namespace Yaml = Slic3r::Biz::Yaml;

    SECTION("feeder_type, type as a fallback")
    {
        const std::string filename =
            Tests::get_datadir().string() + "/presets/hw-config-feeder-type.yaml";
        IO::HwConfigLoader loader;
        REQUIRE_NOTHROW(loader.load(filename));
        const auto& feeders = loader.result().defs.at(PrinterTechnology::FFF).feeders;
        REQUIRE(feeders.size() == 4);
        CHECK(feeders.at("feeder_type key").type == FeederType::Manual);
        CHECK(feeders.at("type key").type == FeederType::Manual);
        CHECK(feeders.at("both keys").type == FeederType::Manual);
        CHECK(feeders.at("no key").type == FeederType::MMU);
    }

    SECTION("An unknown feeder_type is a parse error, like an unknown type")
    {
        const std::string filename =
            Tests::get_datadir().string() + "/presets/hw-config-feeder-type-invalid.yaml";
        IO::HwConfigLoader loader;
        CHECK_THROWS_AS(loader.load(filename), Yaml::ParseError);
    }
}
