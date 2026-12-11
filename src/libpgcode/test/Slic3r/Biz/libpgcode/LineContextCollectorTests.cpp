#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "Slic3r/Biz/libpgcode/ToolSelection.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Slic3r::Biz::libpgcode;
using Slic3r::Domain::GCodeExtrusionRole;
using Slic3r::Domain::GCodeFlavor;

namespace {

ProcessorConfig processor_config(const GCodeFlavor flavor, const uint8_t tools)
{
    ProcessorConfig config;
    config.producer           = GCodeProducer::PrusaSlicer;
    config.flavor             = flavor;
    config.extruders.count    = tools;
    config.line_kinds_enabled = true;
    return config;
}

std::string joined(const std::vector<std::string>& lines)
{
    std::string gcode;
    for (const std::string& line : lines)
        gcode += line + "\n";
    return gcode;
}

// The move kinds of the lines with their contexts: the G-code goes through the collector and the
// processor the way the G-code export writes it.
std::vector<MoveKind> kinds(
    const std::vector<std::string>& lines,
    const GCodeFlavor flavor = GCodeFlavor::gcfMarlinFirmware
)
{
    LineContextCollector collector;
    Processor processor(processor_config(flavor, 1));
    // Two chunks, the processor records the kinds of each.
    std::string first =
        joined(std::vector<std::string>(lines.begin(), lines.begin() + lines.size() / 2));
    std::string second =
        joined(std::vector<std::string>(lines.begin() + lines.size() / 2, lines.end()));
    for (std::string* chunk : {&first, &second}) {
        collector.process(*chunk);
        processor.process_buffer(std::move(*chunk));
    }
    ProcessorResult result = processor.finalize();
    REQUIRE(result.line_kinds.size() == lines.size());
    REQUIRE(collector.attach_to(result.gcode(), {}, std::move(result.line_kinds)));
    std::vector<MoveKind> out;
    for (size_t i = 0; i < result.gcode().size(); ++i)
        out.emplace_back(result.gcode().context(i).kind);
    return out;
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

TEST_CASE("Move kinds with relative extrusion", "[LineContext]")
{
    CHECK(
        kinds({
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
            "G2 X3 Y1 I1 J0 E0.2",
            "G3 X1 Y1 I-1 J0",
            "G1 X2 Y2 E-0.2",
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
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Travel,
            // A retraction while moving.
            MoveKind::Travel,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
        }
    );
}

TEST_CASE("Move kinds with absolute extrusion and G92", "[LineContext]")
{
    CHECK(
        kinds({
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
            // An extrusion to the current position primes.
            "G90",
            "G1 X31 Y10 E2",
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
            MoveKind::Travel,
            MoveKind::Retract,
            MoveKind::Extrude,
            MoveKind::Other,
            MoveKind::Unretract,
        }
    );
}

TEST_CASE("Move kinds keep the relative extrusion over a positioning change", "[LineContext]")
{
    // M83 makes the extrusion relative regardless of G90, which only resets the positioning of the axes.
    const std::vector<std::string> lines{
        "G90",
        "M83",
        "G1 X1 Y1 E1",
        "G91",
        "G1 Z0.2",
        "G90",
        "G1 X2 E0.5",
        "G1 X3 E-0.1",
        "M82",
        "G92 E0",
        "G1 X4 E0.5",
    };
    const std::vector<MoveKind> expected{
        MoveKind::Other,
        MoveKind::Other,
        MoveKind::Extrude,
        MoveKind::Other,
        MoveKind::ZHop,
        MoveKind::Other,
        MoveKind::Extrude,
        MoveKind::Travel,
        MoveKind::Other,
        MoveKind::Other,
        MoveKind::Extrude,
    };
    for (const GCodeFlavor flavor :
         {GCodeFlavor::gcfKlipper,
          GCodeFlavor::gcfMarlinFirmware,
          GCodeFlavor::gcfRepRapFirmware,
          GCodeFlavor::gcfSailfish})
    {
        CAPTURE(int(flavor));
        CHECK(kinds(lines, flavor) == expected);
    }
}

TEST_CASE("Move kinds of lines the processor does not read as moves", "[LineContext]")
{
    // The processor reads the command up to the first blank: compact words, line numbers and
    // parenthesized comments before the first blank are not moves. It reads the E axis for all flavors.
    CHECK(
        kinds({
            "M83",
            "G1X10E1",
            "N42 G1 X20 E.5*26",
            "G1(move) X10 E1",
            "g1 x1 e1",
            "G1 X10 Y10 A1",
            "G1 X11 E1",
            "G1.1 X12 E1",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Travel,
            MoveKind::Extrude,
            MoveKind::Other,
        }
    );
    CHECK(
        kinds({"M83", "G1 X1 Y1 A0.5", "G1 X2 E0.5"}, GCodeFlavor::gcfMach3)
        == std::vector<MoveKind>{MoveKind::Other, MoveKind::Travel, MoveKind::Extrude}
    );
}

TEST_CASE("Move kinds inside a wipe block and of firmware retractions", "[LineContext]")
{
    CHECK(
        kinds({
            "M83",
            ";WIPE_START",
            "G1 F8640",
            "G1 X1 Y2 E-0.3",
            "G1 X2 Y2 E-0.1",
            ";WIPE_END",
            "G1 X5 Y5",
            "G10",
            "G1 X6 Y5",
        })
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Other,
            MoveKind::Wipe,
            MoveKind::Wipe,
            MoveKind::Other,
            MoveKind::Travel,
            MoveKind::Retract,
            MoveKind::Travel,
        }
    );
}

TEST_CASE("Move kinds of lines ended by a lone carriage return", "[LineContext]")
{
    // The processor reads two lines, the line of the G-code is one: it gets the kind of the last move.
    CHECK(
        kinds({"M83", "G1 X1 Y1 E1\rG1 X2", "G1 X3 E1\r", "G1 E-1"})
        == std::vector<
            MoveKind>{MoveKind::Other, MoveKind::Travel, MoveKind::Extrude, MoveKind::Retract}
    );
}

TEST_CASE("Move kinds of a line with a null character", "[LineContext]")
{
    // The processor stops reading at the null character: the line keeps the kind of the move read
    // before it, the rest of the buffer is not read.
    using namespace std::string_literals;
    Processor processor(processor_config(GCodeFlavor::gcfMarlinFirmware, 1));
    processor.process_buffer("M83\n"s);
    processor.process_buffer("G1 X9 E4\0 ignored\nG1 X10 E5\n"s);
    processor.process_buffer("G1 X11 E1\nG1 X12\0\n"s);
    const ProcessorResult result = processor.finalize();
    CHECK(
        result.line_kinds
        == std::vector<MoveKind>{
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Other,
            MoveKind::Extrude,
            MoveKind::Travel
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
    // The kinds detected by the processor.
    REQUIRE(collector.attach_to(
        view,
        objects,
        {MoveKind::Other,
         MoveKind::Other,
         MoveKind::Extrude,
         MoveKind::Extrude,
         MoveKind::Travel,
         MoveKind::Other}
    ));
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

    // Equal contexts share one table entry: the five recorded contexts and three of them with a kind.
    CHECK(view.context_id(4) != view.context_id(5));
    CHECK(view.context_table()->size() == 8);
}

TEST_CASE("Collector refuses to attach to a different text", "[LineContext]")
{
    LineContextCollector collector;
    std::string chunk = "G1 X1\nG1 X2\n";
    collector.process(chunk);
    LineView view(std::string("G1 X1\n"));
    CHECK(!collector.attach_to(view, {}, {MoveKind::Other}));
    CHECK(!view.has_contexts());

    // The kinds have to match the lines as well.
    LineContextCollector other;
    std::string line = "G1 X1\n";
    other.process(line);
    LineView same(std::string("G1 X1\n"));
    CHECK(!other.attach_to(same, {}, {}));
    CHECK(!same.has_contexts());
    CHECK(other.attach_to(same, {}, {MoveKind::Travel}));
    CHECK(same.context(0).kind == MoveKind::Travel);
}

TEST_CASE("Contexts are attached from the line views a G-code was assembled from", "[LineContext]")
{
    // A source with contexts of two layers and an object.
    LineView source(std::string(";LAYER_CHANGE\nG1 X1 E1\nG1 X2\nG1 X3 E1\n"));
    auto table = std::make_shared<LineContextTable>();
    LineContext first;
    first.layer              = 0;
    first.object             = 0;
    first.kind               = MoveKind::Other;
    LineContext second       = first;
    second.layer             = 1;
    const uint32_t first_id  = table->intern(first);
    const uint32_t second_id = table->intern(second);
    source.set_contexts(table, {first_id, first_id, second_id, second_id});
    ObjectInfo object;
    object.id   = 3;
    object.name = "cube";
    source.set_objects({object});

    SECTION("the contexts of the source with the kinds of the analysis")
    {
        LineView gcode(std::string(source.str()));
        const std::vector<MoveKind>
            kinds{MoveKind::Other, MoveKind::Extrude, MoveKind::Travel, MoveKind::Extrude};
        REQUIRE(attach_contexts(gcode, source, kinds));
        REQUIRE(gcode.has_contexts());
        for (size_t i = 0; i < gcode.size(); ++i) {
            LineContext expected = source.context(i);
            expected.kind        = kinds[i];
            CHECK(gcode.context(i) == expected);
        }
        // One context per used pair of a source context and a kind.
        CHECK(gcode.context_table()->size() == 4);
        REQUIRE(gcode.objects().size() == 1);
        CHECK(gcode.objects().front().name == "cube");
        // The source is not changed.
        CHECK(source.context(1).kind == MoveKind::Other);
    }
    SECTION("a source without contexts")
    {
        LineView gcode(std::string(source.str()));
        gcode.set_contexts(table, {first_id, first_id, first_id, first_id});
        const LineView plain(std::string(source.str()));
        CHECK_FALSE(attach_contexts(gcode, plain, std::vector<MoveKind>(4, MoveKind::Other)));
        CHECK_FALSE(gcode.has_contexts());
    }
    SECTION("other numbers of lines or kinds")
    {
        LineView longer(std::string(source.str() + "G1 X4\n"));
        CHECK_FALSE(attach_contexts(longer, source, std::vector<MoveKind>(5, MoveKind::Other)));
        CHECK_FALSE(longer.has_contexts());
        LineView gcode(std::string(source.str()));
        CHECK_FALSE(attach_contexts(gcode, source, std::vector<MoveKind>(3, MoveKind::Other)));
        CHECK_FALSE(gcode.has_contexts());
    }
}

TEST_CASE("Layer changes are counted like the processor counts them", "[LineContext]")
{
    const std::vector<std::string> lines{
        ";LAYER_CHANGE",
        "  ;  LAYER_CHANGE annotated",
        ";LAYER_CHANGE_X",
        "; layer change",
        "G1 X1 ;LAYER_CHANGE",
        ";Z:0.2",
        ";HEIGHT:0.2\r;LAYER_CHANGE",
        "G1 X2 E1",
        ";LAYER_CHANGE\r",
        "M84",
    };
    const std::string gcode{joined(lines)};

    Processor processor(processor_config(GCodeFlavor::gcfMarlinFirmware, 1));
    processor.process_buffer(std::string{gcode});
    const ProcessorResult result{processor.finalize()};

    CHECK(count_layer_changes(LineView(std::string{gcode})) == 5);
    CHECK(result.layer_changes == 5);
}

TEST_CASE("Contexts of a G-code without them are derived from its tags", "[LineContext]")
{
    const std::vector<std::string> lines{
        "G28", // 0: before the first layer
        "T1", // 1: tool 1
        ";LAYER_CHANGE", // 2: layer 0 at 0.2
        ";Z:0.2", // 3
        ";HEIGHT:0.2", // 4
        ";TYPE:External perimeter", // 5
        "G1 X10 Y10 E1", // 6
        "G1 X20 Y10", // 7
        ";TYPE:Solid infill", // 8
        "G1 X20 Y20 E2", // 9
        "T0 ; back", // 10: tool 0
        "T1X", // 11: not a tool change
        ";LAYER_CHANGE", // 12: layer 1 at 0.4
        ";Z:0.4", // 13
        "G1 X30 Y20 E3", // 14
        ";TYPE:Unknown role", // 15
    };

    // The kinds the G-code processor detects.
    Processor processor(processor_config(GCodeFlavor::gcfMarlinFirmware, 2));
    processor.process_buffer(joined(lines));
    ProcessorResult result = processor.finalize();
    REQUIRE(result.line_kinds.size() == lines.size());
    const std::vector<MoveKind> line_kinds = result.line_kinds;

    LineView gcode(joined(lines));
    REQUIRE(set_tag_contexts(gcode, line_kinds));
    REQUIRE(gcode.has_contexts());
    CHECK(gcode.objects().empty());

    CHECK(gcode.context(0).layer == -1);
    CHECK(gcode.context(0).tool == -1);
    CHECK(gcode.context(1).tool == 1);
    CHECK(gcode.context(2).layer == 0);
    CHECK(gcode.context(2).z == 0.2f);
    CHECK(gcode.context(5).role == GCodeExtrusionRole::ExternalPerimeter);
    CHECK(gcode.context(6).role == GCodeExtrusionRole::ExternalPerimeter);
    CHECK(gcode.context(6).kind == MoveKind::Extrude);
    CHECK(gcode.context(7).kind == MoveKind::Travel);
    CHECK(gcode.context(9).role == GCodeExtrusionRole::SolidInfill);
    CHECK(gcode.context(10).tool == 0);
    CHECK(gcode.context(11).tool == 0);
    CHECK(gcode.context(12).layer == 1);
    CHECK(gcode.context(12).z == 0.4f);
    CHECK(gcode.context(14).layer == 1);
    CHECK(gcode.context(14).role == GCodeExtrusionRole::SolidInfill);
    CHECK(gcode.context(15).role == GCodeExtrusionRole::None);
    for (size_t i = 0; i < gcode.size(); ++i) {
        INFO(i);
        CHECK(gcode.context(i).source == LineSource::Generated);
        CHECK(gcode.context(i).kind == line_kinds[i]);
        CHECK(gcode.context(i).object == -1);
    }

    SECTION("Without kinds, every line is MoveKind::Other")
    {
        LineView without_kinds(joined(lines));
        REQUIRE(set_tag_contexts(without_kinds, {}));
        CHECK(without_kinds.context(6).kind == MoveKind::Other);
        CHECK(without_kinds.context(12).layer == 1);
    }
    SECTION("Kinds of another G-code are refused")
    {
        LineView other(joined(lines));
        CHECK_FALSE(set_tag_contexts(other, std::vector<MoveKind>(3, MoveKind::Other)));
        CHECK_FALSE(other.has_contexts());
    }
}
