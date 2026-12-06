#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/libpgcode/ContextMarker.hpp"
#include "Slic3r/Biz/libpgcode/LineContext.hpp"

using namespace Slic3r::Biz::libpgcode;
using Slic3r::Domain::GCodeExtrusionRole;

namespace {

LineContext make_context()
{
    LineContext context;
    context.layer             = 12;
    context.z                 = 2.55f;
    context.role              = GCodeExtrusionRole::ExternalPerimeter;
    context.object            = 3;
    context.tool              = 1;
    context.source            = LineSource::WipeTower;
    context.source_plugin     = 7;
    context.loop              = LoopKind::Hole;
    context.perimeter_depth   = 0;
    context.perimeter_ordinal = 4;
    context.island            = 9;
    return context;
}

} // namespace

TEST_CASE("Context marker round trip", "[LineContext]")
{
    const LineContext from;
    const LineContext to = make_context();

    const std::string marker = encode_context_marker(from, to);
    CHECK(marker.substr(0, CONTEXT_MARKER.size()) == CONTEXT_MARKER);
    CHECK(marker.back() == '\n');
    CHECK(is_context_marker(marker));

    LineContext decoded;
    REQUIRE(decode_context_marker(marker, decoded));
    CHECK(decoded == to);
}

TEST_CASE("Context marker carries only the changed fields", "[LineContext]")
{
    const LineContext from = make_context();
    LineContext to         = from;
    CHECK(encode_context_marker(from, to).empty());

    to.layer = 13;
    to.z     = 2.75f;
    CHECK(encode_context_marker(from, to) == ";@ctx layer=13 z=2.75\n");

    // A full marker restates every field.
    LineContext decoded;
    REQUIRE(decode_context_marker(encode_context_marker(from, from, true), decoded));
    CHECK(decoded == from);
}

TEST_CASE("Context marker never carries the move kind", "[LineContext]")
{
    const LineContext from;
    LineContext to;
    to.kind = MoveKind::Extrude;
    CHECK(encode_context_marker(from, to).empty());
}

TEST_CASE("Context marker z is formatted without locale and trailing zeros", "[LineContext]")
{
    LineContext from;
    LineContext to;
    to.z = 0.2f;
    CHECK(encode_context_marker(from, to) == ";@ctx z=0.2\n");
    to.z = 10.f;
    CHECK(encode_context_marker(from, to) == ";@ctx z=10\n");
    to.z = 0.05f;
    CHECK(encode_context_marker(from, to) == ";@ctx z=0.05\n");
    to.z = -0.15f;
    LineContext decoded;
    REQUIRE(decode_context_marker(encode_context_marker(from, to), decoded));
    CHECK(decoded.z == to.z);
}

TEST_CASE("Context marker decoding ignores unknown keys and malformed values", "[LineContext]")
{
    LineContext context        = make_context();
    const LineContext original = context;
    REQUIRE(decode_context_marker(";@ctx future=1 layer=x role=200 source=-1 island=5\n", context));
    LineContext expected = original;
    expected.island      = 5;
    CHECK(context == expected);

    CHECK(!decode_context_marker("; @ctx layer=1", context));
    CHECK(!decode_context_marker(";@ctxlayer=1", context));
    CHECK(context == expected);
}

TEST_CASE("Context marker detection", "[LineContext]")
{
    CHECK(is_context_marker(";@ctx"));
    CHECK(is_context_marker(";@ctx\n"));
    CHECK(is_context_marker(";@ctx layer=1\n"));
    CHECK(!is_context_marker("; @ctx layer=1\n"));
    CHECK(!is_context_marker(" ;@ctx layer=1\n"));
    CHECK(!is_context_marker(";@ctxx\n"));
    CHECK(!is_context_marker("G1 X1 ;@ctx\n"));
}

TEST_CASE("Spoofed context markers are escaped", "[LineContext]")
{
    std::string text = ";@ctx layer=5\nG1 X1\n;@ctx\nM117 ;@ctx\n;@ctxfoo\n;@ctx role=1";
    CHECK(escape_context_markers(text));
    CHECK(text == "; @ctx layer=5\nG1 X1\n; @ctx\nM117 ;@ctx\n;@ctxfoo\n; @ctx role=1");

    std::string clean = "G1 X1\n; @ctx\n";
    CHECK(!escape_context_markers(clean));
    CHECK(clean == "G1 X1\n; @ctx\n");
}

TEST_CASE("Masking context markers keeps their positions", "[LineContext]")
{
    const std::string gcode =
        ";@ctx layer=0\nA\nB\n;@ctx role=1\n;@ctx island=2\nC\n;@ctx layer=1\n";
    const MaskedContextMarkers masked = mask_context_markers(gcode);
    CHECK(masked.text == "A\nB\nC\n");
    REQUIRE(masked.markers.size() == 4);
    CHECK(masked.markers[0].first == 0);
    CHECK(masked.markers[1].first == 4);
    CHECK(masked.markers[2].first == 4);
    CHECK(masked.markers[3].first == 6);
    CHECK(unmask_context_markers(masked) == gcode);
}

TEST_CASE("Text edits move the context markers with the text", "[LineContext]")
{
    const std::string gcode =
        ";@ctx layer=0\nA\nB\n;@ctx role=1\n;@ctx island=2\nC\n;@ctx layer=1\n";
    const auto edited = [&gcode](const std::vector<TextEdit>& edits)
    {
        MaskedContextMarkers masked = mask_context_markers(gcode);
        apply_text_edits(masked, edits);
        return unmask_context_markers(masked);
    };

    // A line expanded to two lines: the following markers stay after both of them.
    CHECK(
        edited({{2, 4, "B1\nB2\n"}})
        == ";@ctx layer=0\nA\nB1\nB2\n;@ctx role=1\n;@ctx island=2\nC\n;@ctx layer=1\n"
    );
    // A deleted line: the markers stay in front of the next line.
    CHECK(
        edited({{2, 4, ""}}) == ";@ctx layer=0\nA\n;@ctx role=1\n;@ctx island=2\nC\n;@ctx layer=1\n"
    );
    // Several edits in one pass, a line inserted at the start goes after the first marker.
    CHECK(
        edited({{0, 0, "S\n"}, {0, 2, "a\n"}, {4, 6, "c\nd\n"}})
        == ";@ctx layer=0\nS\na\nB\n;@ctx role=1\n;@ctx island=2\nc\nd\n;@ctx layer=1\n"
    );
    // A replacement spanning markers keeps them on the same lines of the replacement.
    CHECK(
        edited({{0, 6, "a\nb\nc\n"}})
        == ";@ctx layer=0\na\nb\n;@ctx role=1\n;@ctx island=2\nc\n;@ctx layer=1\n"
    );
    // ... or at its end if the replacement has fewer lines.
    CHECK(
        edited({{0, 6, "abc\n"}})
        == ";@ctx layer=0\nabc\n;@ctx role=1\n;@ctx island=2\n;@ctx layer=1\n"
    );
    // A removed line break: the markers go in front of the next line.
    CHECK(
        edited({{3, 4, ""}})
        == ";@ctx layer=0\nA\nBC\n;@ctx role=1\n;@ctx island=2\n;@ctx layer=1\n"
    );
}

TEST_CASE("A context marker is never appended to an unterminated line", "[LineContext]")
{
    MaskedContextMarkers masked;
    masked.text    = "a\nb";
    masked.markers = {{0, ";@ctx layer=0\n"}, {2, ";@ctx layer=1\n"}, {3, ";@ctx layer=2\n"}};
    CHECK(unmask_context_markers(masked) == ";@ctx layer=0\na\n;@ctx layer=1\n;@ctx layer=2\nb");
}

TEST_CASE("Escaping masked text keeps the context markers on their lines", "[LineContext]")
{
    MaskedContextMarkers masked = mask_context_markers("A\n;@ctx role=1\n");
    masked.text += ";@ctx layer=9\nB\n";
    CHECK(escape_context_markers(masked));
    CHECK(masked.text == "A\n; @ctx layer=9\nB\n");
    CHECK(unmask_context_markers(masked) == "A\n;@ctx role=1\n; @ctx layer=9\nB\n");
}

TEST_CASE("Masking text without markers is a no-op", "[LineContext]")
{
    const std::string gcode           = "G1 X1\nG1 X2\n";
    const MaskedContextMarkers masked = mask_context_markers(gcode);
    CHECK(masked.text == gcode);
    CHECK(masked.markers.empty());
    CHECK(unmask_context_markers(masked) == gcode);
}

TEST_CASE("Line contexts are interned by value", "[LineContext]")
{
    LineContextTable table;
    const LineContext a = make_context();
    LineContext b       = a;
    b.kind              = MoveKind::Travel;

    const uint32_t id_a = table.intern(a);
    const uint32_t id_b = table.intern(b);
    CHECK(id_a != id_b);
    CHECK(table.intern(a) == id_a);
    CHECK(table.intern(make_context()) == id_a);
    CHECK(table.size() == 2);
    CHECK(table[id_a] == a);
    CHECK(table[id_b] == b);
}
