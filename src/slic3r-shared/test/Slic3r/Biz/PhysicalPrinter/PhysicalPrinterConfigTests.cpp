#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include <nlohmann/json.hpp>

#include <string>

using Slic3r::Biz::PhysicalPrinter::connect_printer_matches;
using Slic3r::Domain::Preset::HwPrinterConfig;

TEST_CASE("A Connect printer matches by its tool count at full width", "[PhysicalPrinterConfig]")
{
    const HwPrinterConfig one_tool{
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {"MK4", "MK4"},
        .tool_count = 1,
        .tools      = {Slic3r::Domain::Preset::HwToolConfig{}},
    };
    nlohmann::json printer{
        {"model", "MK4"},
        {"base_model", "MK4"},
        {"tool_count", 1},
        {"tools", {{"0", nlohmann::json::object()}}},
    };
    CHECK(connect_printer_matches(printer.dump(), one_tool));
    printer.erase("tool_count");
    CHECK_FALSE(connect_printer_matches(printer.dump(), one_tool));

    const nlohmann::json tool_count = GENERATE(
        nlohmann::json(257),
        nlohmann::json(65537),
        nlohmann::json(-255),
        nlohmann::json(1e300),
        nlohmann::json(-1e300),
        nlohmann::json(1.5),
        nlohmann::json("1")
    );
    INFO("tool_count " << tool_count.dump());
    printer["tool_count"] = tool_count;
    CHECK_FALSE(connect_printer_matches(printer.dump(), one_tool));
}
