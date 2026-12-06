#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"

#include <vector>

using namespace Slic3r::Biz::libpgcode;
using Slic3r::Domain::GCodeExtrusionRole;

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
