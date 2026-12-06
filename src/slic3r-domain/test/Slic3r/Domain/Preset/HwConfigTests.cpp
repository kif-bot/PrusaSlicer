#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Domain/TestUtils.hpp"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace Slic3r::Domain;
using namespace Slic3r::Domain::Preset;

using Addresses = std::vector<Address>;
using Slic3r::Test::build_fff_printer_config;


Addresses iterate(const HwPrinterConfig& config)
{
    Addresses visited_addresses;
    for (auto it : MaterialIterator(config))
        visited_addresses.push_back(it.address());
    return visited_addresses;
}

TEST_CASE("MaterialIterator")
{
    SECTION("Single-tool")
    {
        HwPrinterConfig printer_config = build_fff_printer_config(1, {});
        printer_config.tools[0].features["x"] = false;
        Addresses visited_addresses = iterate(printer_config);
        REQUIRE(visited_addresses == Addresses{{0}});

        auto it = begin(MaterialIterator{printer_config});
        REQUIRE(it.is_valid());
        REQUIRE(it.address() == Address{0});
        REQUIRE(it.feeder_count() == 0);
        REQUIRE(std::get<bool>(it.tool_config().features.find("x")->second) == false);

        ++it;
        REQUIRE(it == end(MaterialIterator{printer_config}));
    }

    SECTION("Multi-tool")
    {
        HwPrinterConfig printer_config = build_fff_printer_config(3, {});
        Addresses visited_addresses = iterate(printer_config);
        REQUIRE(visited_addresses == Addresses{{0}, {1}, {2}});
    }

    SECTION("Single-tool with feeder")
    {
        HwPrinterConfig printer_config = build_fff_printer_config(
            1,
            {
                {
                    {0}, HwFeederConfig{
                        .slot_count = 3,
                        .features = {{"x", 2.f}}
                    }
                }
            }
        );
        printer_config.tools[0].features["x"] = 1.f;

        Addresses visited_addresses = iterate(printer_config);
        REQUIRE(visited_addresses == Addresses{{0, 0}, {0, 1}, {0, 2}});

        auto it = begin(MaterialIterator{printer_config});
        for (uint8_t i = 0; i < 3; i++) {
            REQUIRE(it != end(MaterialIterator{printer_config}));
            REQUIRE(it.is_valid());

            REQUIRE(it.address() == Address{0,  i});
            REQUIRE(it.feeder_count() == 1);
            REQUIRE(std::get<double>(it.tool_config().features.find("x")->second) == 1.0f);
            REQUIRE(std::get<double>(it.feeder_config(0).features.find("x")->second) == 2.0f);

            ++it;
        }

        REQUIRE(it == end(MaterialIterator{printer_config}));
        REQUIRE(it.is_valid() == false);
    }

    SECTION("Single-tool with nested feeder")
    {
        HwPrinterConfig printer_config = build_fff_printer_config(
            1, {
                {
                    {0}, HwFeederConfig{.slot_count = 3}
                },
                {
                    {0,0}, HwFeederConfig{.slot_count = 3}}
                }
            );

        Addresses visited_addresses = iterate(printer_config);
        REQUIRE(visited_addresses == Addresses{{0, 0, 0}, {0, 0, 1}, {0, 0, 2}, {0, 1}, {0, 2}});
    }

    SECTION("Multi-tool with nested feeder")
    {
        HwPrinterConfig printer_config = build_fff_printer_config(
            3, {
                {
                    {0}, HwFeederConfig{.slot_count = 3}
                },
                {
                    {0,0}, HwFeederConfig{.slot_count = 3}}
                }
            );

        Addresses visited_addresses = iterate(printer_config);
        REQUIRE(visited_addresses == Addresses{{0, 0, 0}, {0, 0, 1}, {0, 0, 2}, {0, 1}, {0, 2}, {1}, {2}});
    }

    SECTION("Multi-tool with multiple feeders")
    {
        HwPrinterConfig printer_config = build_fff_printer_config(
            3, {{{1}, HwFeederConfig{.slot_count = 3}}, {{2}, HwFeederConfig{.slot_count = 3}}}
        );

        Addresses visited_addresses = iterate(printer_config);
        REQUIRE(visited_addresses == Addresses{{0}, {1, 0}, {1, 1}, {1, 2}, {2, 0}, {2, 1}, {2, 2}});
    }
}

TEST_CASE("A consistent hardware configuration visits each material slot")
{
    const HwPrinterConfig printer_config{GENERATE(
        build_fff_printer_config(1, {}),
        build_fff_printer_config(3, {}),
        build_fff_printer_config(1, {{{0}, HwFeederConfig{.slot_count = 3}}}),
        build_fff_printer_config(
            1,
            {{{0}, HwFeederConfig{.slot_count = 3}}, {{0, 1}, HwFeederConfig{.slot_count = 2}}}
        ),
        build_fff_printer_config(
            2,
            {{{0}, HwFeederConfig{.slot_count = 2}}, {{1}, HwFeederConfig{.slot_count = 256}}}
        )
    )};

    REQUIRE_FALSE(get_consistency_issue(printer_config).has_value());
    const Addresses visited_addresses{iterate(printer_config)};
    REQUIRE(visited_addresses.size() == printer_config.material_slot_count());
    for (std::size_t slot{}; slot < visited_addresses.size(); ++slot) {
        CHECK(
            MaterialIterator::from_slot_index(printer_config, slot).address()
            == visited_addresses[slot]
        );
    }
}

TEST_CASE("An inconsistent hardware configuration is reported")
{
    HwPrinterConfig printer_config{build_fff_printer_config(2, {})};
    const std::string inconsistency{GENERATE(
        std::string{"tool count"},
        std::string{"no tool"},
        std::string{"no nozzle diameter"},
        std::string{"feeder without slots"},
        std::string{"feeder of too many slots"},
        std::string{"feeder at a missing tool"},
        std::string{"feeder at no tool"},
        std::string{"feeder at a missing feeder"},
        std::string{"feeder at a missing slot"}
    )};
    INFO(inconsistency);
    if (inconsistency == "tool count") {
        printer_config.tool_count = 3;
    } else if (inconsistency == "no tool") {
        printer_config.tool_count = 0;
        printer_config.tools.clear();
    } else if (inconsistency == "no nozzle diameter") {
        printer_config.tools[1].features.erase("nozzle_diameter");
    } else if (inconsistency == "feeder without slots") {
        printer_config.feeders[{0}] = HwFeederConfig{.slot_count = 0};
    } else if (inconsistency == "feeder of too many slots") {
        printer_config.feeders[{0}] = HwFeederConfig{.slot_count = MAX_FEEDER_SLOT_COUNT + 1};
    } else if (inconsistency == "feeder at a missing tool") {
        printer_config.feeders[{2}] = HwFeederConfig{.slot_count = 3};
    } else if (inconsistency == "feeder at no tool") {
        printer_config.feeders[Address{}] = HwFeederConfig{.slot_count = 3};
    } else if (inconsistency == "feeder at a missing feeder") {
        printer_config.feeders[{0, 0}] = HwFeederConfig{.slot_count = 3};
    } else {
        printer_config.feeders[{0}]    = HwFeederConfig{.slot_count = 2};
        printer_config.feeders[{0, 2}] = HwFeederConfig{.slot_count = 3};
    }
    CHECK(get_consistency_issue(printer_config).has_value());
}

TEST_CASE("Address is parsed from its whole text")
{
    CHECK(to_address("0") == Address{0});
    CHECK(to_address("1.0.255") == Address{1, 0, 255});
    for (const std::string text : {"", ".", "1.", ".1", "256", "-1", "1x", "1.x", "0x1", " 1"}) {
        INFO(text);
        CHECK_FALSE(to_address(text).has_value());
    }
}
