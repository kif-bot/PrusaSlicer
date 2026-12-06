#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "Slic3r/Biz/libpgcode/ToolSelection.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Slic3r::Biz::libpgcode;
using Slic3r::Domain::GCodeExtrusionRole;
using Slic3r::Domain::GCodeFlavor;

namespace {

std::vector<MoveKind>
classify(const std::vector<std::string>& lines, const char extrusion_axis = 'E')
{
    MoveKindClassifier classifier;
    classifier.set_extrusion_axis(extrusion_axis);
    std::vector<MoveKind> out;
    for (const std::string& line : lines)
        out.emplace_back(classifier.classify(line));
    return out;
}

ProcessorConfig processor_config(const GCodeFlavor flavor, const uint8_t tools)
{
    ProcessorConfig config;
    config.producer           = GCodeProducer::PrusaSlicer;
    config.flavor             = flavor;
    config.extruders.count    = tools;
    return config;
}

std::string joined(const std::vector<std::string>& lines)
{
    std::string gcode;
    for (const std::string& line : lines)
        gcode += line + "\n";
    return gcode;
}

// Line index -> tool, for each line on which the processor changes the tool.
std::map<size_t, int>
processor_tool_changes(const std::vector<std::string>& lines, const GCodeFlavor flavor)
{
    Processor processor(processor_config(flavor, 3));
    processor.process_buffer(joined(lines));
    const ProcessorResult result = processor.finalize();
    std::map<size_t, int> changes;
    int tool = 0;
    for (const MoveVertex& move : *result.const_moves())
        // A selection of a tool out of range is stored with the current tool.
        if (move.type == MoveType::ToolChange && move.extruder_id != tool) {
            // The ids of the lines start at one.
            REQUIRE(move.gcode_id >= 1);
            tool                       = move.extruder_id;
            changes[move.gcode_id - 1] = tool;
        }
    return changes;
}

// Line index -> tool, for each line on which tool_selection() changes the tool. The processor starts
// with the first tool and keeps it on a deselection (T-1).
std::map<size_t, int>
selected_tool_changes(const std::vector<std::string>& lines, const GCodeFlavor flavor)
{
    std::map<size_t, int> changes;
    int tool = 0;
    for (size_t i = 0; i < lines.size(); ++i)
        if (const std::optional<int> selected = tool_selection(lines[i], flavor, 3);
            selected && *selected >= 0 && *selected != tool)
        {
            tool       = *selected;
            changes[i] = tool;
        }
    return changes;
}

} // namespace

TEST_CASE("Move kind with relative extrusion", "[LineContext]")
{
    CHECK(
        classify({
            "M83",
            "G1 X10 Y10 E0.5",
            "G1 X20 Y10",
            "G0 X30 F7200",
            "G1 E-0.8 F2100",
            "G1 E0.8",
            "G1 Z0.6",
            "G1 Z0.4",
            "G1 F1800",
            "G1 X1 Y1 E0",
            "G2 X5 Y5 I1 J1 E0.2",
            "G3 X5 Y6 I1 J1",
            "M106 S255",
            "; comment",
            "",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Travel,
            MoveKind::Travel,
            MoveKind::Retract,
            MoveKind::Unretract,
            MoveKind::ZHop,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
        }
    );
}

TEST_CASE("Move kind with absolute extrusion and G92", "[LineContext]")
{
    CHECK(
        classify({
            "G90",
            "M82",
            "G92 E0",
            "G1 X10 Y10 E1.5",
            "G1 E0.7",
            "G1 E1.5",
            "G1 X20 E1.5",
            "G92 E0",
            "G1 X30 E0.4 ; with a comment",
            "G1 Z5",
            "G1 Z5",
            "G91",
            "G1 Z1",
            "G1 Z-1",
            "G1 E-1",
            "G1 X1 E1",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Retract,
            MoveKind::Unretract,
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::ZHop,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::ZHop,
            MoveKind::Other,
            MoveKind::Retract,
            MoveKind::Extrude,
        }
    );
}

TEST_CASE("Move kind of commands without blanks between the words", "[LineContext]")
{
    // An exponent is not a part of a G-code number: X10E1 are two words.
    CHECK(
        classify({
            "M83",
            "G1X10E1",
            "G1X10Y5E.5F1800",
            "G1E-0.8",
            "G1E+0.8",
            "G1Z0.6",
            "G0X1Y1",
            "G92E0",
            "G1X5E-1 ; comment",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Extrude,
            MoveKind::Retract,
            MoveKind::Unretract,
            MoveKind::ZHop,
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::Other,
        }
    );
    CHECK(
        classify({
            "G90",
            "M82",
            "G92E5",
            "G1X10E6",
            "G1E5.2",
            "G92E0",
            "G1X20E0.5",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Retract,
            MoveKind::Other,
            MoveKind::Extrude,
        }
    );
}

TEST_CASE("Move kind with another extrusion axis", "[LineContext]")
{
    // Mach3/LinuxCNC and Machinekit extrude on the A axis, E is not an extrusion there.
    CHECK(
        classify(
            {
                "G90",
                "M82",
                "G92 A0",
                "G1 X10 Y10 A1.5",
                "G1 A0.7",
                "G1 A1.5",
                "G1 X20 Y10 E5",
                "G92 A0",
                "G1X30A0.4",
                "G1 Z5",
            },
            'A'
        )
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Retract,
            MoveKind::Unretract,
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::ZHop,
        }
    );
    // A lower case axis letter is accepted.
    CHECK(
        classify({"M83", "G1 X1 Y1 A0.2", "G1 A-0.5"}, 'a')
        == std::vector<MoveKind>{MoveKind::Other, MoveKind::Extrude, MoveKind::Retract}
    );
    // Without an extrusion axis nothing extrudes.
    CHECK(
        classify({"M83", "G1 X1 Y1 E0.2", "G1 E-0.5", "G1 Z1"}, '\0')
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::ZHop,
        }
    );
}

TEST_CASE("Move kind ignores comments, line numbers and checksums", "[LineContext]")
{
    CHECK(
        classify({
            "M83",
            // Parenthesized comments do not contain words.
            "G1 X10 (1E2)",
            "G1 X10 (comment E2 )",
            "G1(move)X10(to x)E1",
            "G1 X10 (unterminated E2",
            // A semicolon inside a parenthesized comment does not start a comment.
            "G1 X10 (a; b) E1",
            "G1 X10 ; E1",
            // Line numbers and checksums.
            "N42 G1 X20 E.5*26",
            "N43 G1 E-0.8*90",
            "N44 G1 X1 Y1*17 E1",
            "n45 g1 x1 e1",
            "(only a comment)",
            "N46",
            "N47 (comment) G1 X1 E1",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Travel,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Retract,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Extrude,
        }
    );
    // Numbered modal commands change the mode of the following lines.
    CHECK(
        classify({
            "N1 M83*20",
            "N2 G1 X1 E0.5*40",
            "N3 M82*21",
            "N4 G92 E10*17",
            "N5 G1 X2 E9*30",
            "N6 G91*33",
            "N7 G1 Z1*12",
            "N8 G90 (absolute)",
            "N9 G1 Z0.5",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::ZHop,
            MoveKind::Other,
            MoveKind::Other,
        }
    );
    // Commands which are not moves, or not a valid code.
    CHECK(
        classify({"M83", "G1.5 X1 E1", "G+1 X1 E1", "GX1 E1", "T1", "G28 X0", "G1 X1 E1"})
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Extrude,
        }
    );
}

TEST_CASE("Tool selection lines", "[LineContext]")
{
    const auto t =
        [](const std::string_view line, const GCodeFlavor flavor = GCodeFlavor::gcfMarlinFirmware)
    { return tool_selection(line, flavor, 3); };
    CHECK(t("T1") == 1);
    CHECK(t("t1") == 1);
    CHECK(t("T0\n") == 0);
    CHECK(t("T0\r\n") == 0);
    CHECK(t("  T2 ; comment") == 2);
    CHECK(t("\tT2") == 2);
    CHECK(t("T1 X10 Y10") == 1);
    CHECK(t("T1;comment") == 1);
    CHECK(t("T1.5") == std::nullopt);
    CHECK(t("T1a") == std::nullopt);
    CHECK(t("T1(comment)") == std::nullopt);
    CHECK(t("T+1") == std::nullopt);
    CHECK(t("T") == std::nullopt);
    CHECK(t("Tx") == std::nullopt);
    CHECK(t("T3") == std::nullopt);
    CHECK(t("T256") == std::nullopt);
    CHECK(t("; T1") == std::nullopt);
    CHECK(t("M104 T1 S200") == std::nullopt);
    // RepRap firmwares deselect all tools with T-1.
    CHECK(t("T-1") == std::nullopt);
    CHECK(t("T-1", GCodeFlavor::gcfRepRapFirmware) == -1);
    CHECK(t("T-1", GCodeFlavor::gcfRepRapSprinter) == -1);
    CHECK(t("T-2", GCodeFlavor::gcfRepRapFirmware) == std::nullopt);
    // The legacy commands of Sailfish and MakerWare, the tool command is the rest of the line from the
    // first T.
    CHECK(t("M108 T2", GCodeFlavor::gcfSailfish) == 2);
    CHECK(t("M108  T2", GCodeFlavor::gcfSailfish) == 2);
    CHECK(t("m108\tT2", GCodeFlavor::gcfSailfish) == 2);
    CHECK(t("M108 T2 ; comment", GCodeFlavor::gcfSailfish) == std::nullopt);
    CHECK(t("M108 t2", GCodeFlavor::gcfSailfish) == std::nullopt);
    CHECK(t("M108 T2", GCodeFlavor::gcfMakerWare) == std::nullopt);
    CHECK(t("M135 T1", GCodeFlavor::gcfMakerWare) == 1);
    CHECK(t("M135\tT1", GCodeFlavor::gcfMakerWare) == 1);
    CHECK(t("M135 T1", GCodeFlavor::gcfSailfish) == std::nullopt);
    CHECK(t("M135 T1") == std::nullopt);
    CHECK(t("T1", GCodeFlavor::gcfMakerWare) == 1);

    CHECK(tool_number("T12") == 12);
    CHECK(tool_number("t-1") == -1);
    CHECK(tool_number("T1 ") == std::nullopt);
    CHECK(legacy_tool_command("M108 T1") == "T1");
    CHECK(legacy_tool_command("M108") == std::nullopt);
}

TEST_CASE("Tool selections agree with the processor", "[LineContext]")
{
    // The lines alternate the tools, so that each accepted selection changes the tool.
    const std::vector<std::pair<GCodeFlavor, std::vector<std::string>>> cases{
        {GCodeFlavor::gcfMarlinFirmware,
         {"T1",         "t2",         "  T0 ; comment",
          "T1 X10 Y10", "T0;comment", "T2.5",
          "T1a",        "T1(c)",      "T+1",
          "Tx",         "Tc",         "T?",
          "T3",         "; T1",       "M104 T1 S200",
          "M108 T1",    "M135 T2",    "T",
          "T-1",        "t1",         "T0\r",
          "\tT2",       "T1 ; c",     "t0"}},
        {GCodeFlavor::gcfMarlinLegacy, {"t1", "T0", "Tx", "T2", "t-1"}},
        {GCodeFlavor::gcfKlipper, {"T1", "t2", "T0", "T9"}},
        {GCodeFlavor::gcfSailfish,
         {"M108 T1",
          "M108  T2",
          "M108\tT0",
          "m108 T1",
          "M108 T2 ; comment",
          "M108 ; T2",
          "M108 t0",
          "M108 T1.5",
          "M135 T0",
          "T0",
          "M108 X1 T2",
          "M1080 T1"}},
        {GCodeFlavor::gcfMakerWare,
         {"M135 T1",
          "M135  T2",
          "M135\tT0",
          "m135 T1",
          "M135 T2 (c)",
          "M108 T2",
          "T2",
          "M135 T-1"}},
        {GCodeFlavor::gcfRepRapFirmware, {"T1", "T-1", "T0", "T-1", "t2", "T-2"}},
        {GCodeFlavor::gcfRepRapSprinter, {"T-1", "T2", "t1"}},
    };
    for (const auto& [flavor, lines] : cases) {
        CAPTURE(int(flavor));
        const std::map<size_t, int> expected = processor_tool_changes(lines, flavor);
        CHECK(!expected.empty());
        CHECK(selected_tool_changes(lines, flavor) == expected);
    }
}

TEST_CASE("Move kind inside a wipe block", "[LineContext]")
{
    CHECK(
        classify({
            "M83",
            ";WIPE_START",
            "G1 F8640",
            "G1 X1 Y2 E-0.3",
            "G1 X2 Y2 E-0.1",
            ";WIPE_END",
            "G1 X5 Y5",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Wipe,
            MoveKind::Wipe,
            MoveKind::Wipe,
            MoveKind::Other,
            MoveKind::Travel,
        }
    );
}

TEST_CASE("Collector strips markers and stamps lines", "[LineContext]")
{
    LineContextCollector collector;

    std::string chunk1 = ";@ctx source=0\n; header\n;@ctx source=2 layer=0 z=0.2\nM83\n";
    collector.process(chunk1);
    CHECK(chunk1 == "; header\nM83\n");

    std::string chunk2 = ";@ctx role=1 object=0\nG1 X1 Y1 E1\n;@ctx role=2\nG1 X2 Y2 E1\n";
    collector.process(chunk2);
    CHECK(chunk2 == "G1 X1 Y1 E1\nG1 X2 Y2 E1\n");

    // A chunk of markers only produces no lines.
    std::string chunk3 = ";@ctx layer=1 z=0.4\n";
    collector.process(chunk3);
    CHECK(chunk3.empty());

    std::string chunk4 = "G1 X3 Y3\n; @ctx not a marker\n";
    collector.process(chunk4);
    CHECK(chunk4 == "G1 X3 Y3\n; @ctx not a marker\n");

    LineView view(chunk1 + chunk2 + chunk4);
    REQUIRE(collector.size() == view.size());
    ObjectTable objects{ObjectInfo{0, "cube", 0, {}}};
    REQUIRE(collector.attach_to(view, objects));
    REQUIRE(view.has_contexts());
    REQUIRE(view.objects() == objects);

    CHECK(view.context(0).source == LineSource::Prologue);
    CHECK(view.context(0).layer == -1);
    CHECK(view.context(1).source == LineSource::Generated);
    CHECK(view.context(1).layer == 0);
    CHECK(view.context(1).z == 0.2f);

    CHECK(view.context(2).role == GCodeExtrusionRole::Perimeter);
    CHECK(view.context(2).object == 0);
    CHECK(view.context(2).kind == MoveKind::Extrude);
    CHECK(view.context(3).role == GCodeExtrusionRole::ExternalPerimeter);
    CHECK(view.context(3).kind == MoveKind::Extrude);

    CHECK(view.context(4).layer == 1);
    CHECK(view.context(4).z == 0.4f);
    CHECK(view.context(4).kind == MoveKind::Travel);
    CHECK(view.context(5).kind == MoveKind::Other);
    CHECK(view.context(5).layer == 1);

    // Equal contexts share one table entry.
    CHECK(view.context_id(4) != view.context_id(5));
    CHECK(view.context_table()->size() == 6);
}

TEST_CASE("Collector refuses to attach to a different text", "[LineContext]")
{
    LineContextCollector collector;
    std::string chunk = "G1 X1\nG1 X2\n";
    collector.process(chunk);
    LineView view(std::string("G1 X1\n"));
    CHECK(!collector.attach_to(view, {}));
    CHECK(!view.has_contexts());
}
