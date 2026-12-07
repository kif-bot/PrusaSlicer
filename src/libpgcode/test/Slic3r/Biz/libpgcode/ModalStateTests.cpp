#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/ModalState.hpp"

#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <vector>

using namespace Slic3r::Biz::libpgcode;

TEST_CASE("G-code words are parsed", "[ModalState]")
{
    const GCodeWords move{parse_gcode_words("G1 X10.5 Y-2 E.25 F1800 ; perimeter\n")};
    CHECK(move.command == "G1");
    CHECK(move.is("g1"));
    CHECK(move.get('X') == 10.5);
    CHECK(move.get('y') == -2.);
    CHECK(move.get('E') == 0.25);
    CHECK(move.get('F') == 1800.);
    CHECK_FALSE(move.has('Z'));
    CHECK(move.has_comment);
    CHECK(move.comment == " perimeter");

    // Bare letters are present without a value, each in its own word.
    const GCodeWords home{parse_gcode_words("G28 X W")};
    CHECK(home.has('X'));
    CHECK_FALSE(home.get('X'));
    CHECK(home.has('W'));
    CHECK_FALSE(home.get('W'));

    const GCodeWords comment{parse_gcode_words(";TYPE:Perimeter")};
    CHECK(comment.command.empty());
    CHECK(comment.comment == "TYPE:Perimeter");

    const GCodeWords empty{parse_gcode_words("")};
    CHECK(empty.command.empty());
    CHECK_FALSE(empty.has_comment);

    // As the G-code reader: the last value of a letter counts, spaces may separate a letter from
    // its value, and lower-case letters, a leading '+' and trailing garbage are not values.
    CHECK(parse_gcode_words("G1 X1 X2").get('X') == 2.);
    const GCodeWords spaced{parse_gcode_words("G1 X 20 Y10\t Z\t0.3")};
    CHECK(spaced.get('X') == 20.);
    CHECK(spaced.get('Y') == 10.);
    CHECK(spaced.get('Z') == 0.3);
    CHECK_FALSE(parse_gcode_words("G1 x10").has('X'));
    CHECK_FALSE(parse_gcode_words("G1 X+5").get('X'));
    CHECK_FALSE(parse_gcode_words("G1 X5mm").get('X'));
}

TEST_CASE("The parameters agree with the G-code reader of the analyser", "[ModalState]")
{
    using Catch::Generators::as;
    using Slic3r::Biz::GCodeReader::GCodeReader;
    using Slic3r::Domain::Axis;
    const std::string line{GENERATE(
        as<std::string>{},
        "G1 X10 Y20",
        "G1 X 20 Y10",
        "G1 X\t20 E 1.5 F 1800 ; comment",
        "G1 X1 X2 Y3",
        "G1 x10 Y5",
        "G1 X+5 Y-5",
        "G1 X5mm Y2",
        "G1 X Y10 Z1",
        "G28 X Y",
        "G28 X Y Z",
        "G28 W",
        "G92 E0 X",
        "G92 X Y Z0.5",
        "G1 X Y Z1 E",
        "G1 X ;comment",
        "G1 X1e1 Y.5 Z-0.",
        "  G0   Z0.2   ",
        "G1X10 Y2",
        "M104 S200 T0 ;X99",
        "G1 *12 X1",
        "G1 X1;Y2"
    )};
    CAPTURE(line);
    const GCodeWords words{parse_gcode_words(line)};
    GCodeReader reader;
    bool parsed{false};
    reader.parse_line(
        line,
        [&](GCodeReader&, const GCodeReader::GCodeLine& gline)
        {
            parsed = true;
            CHECK(words.command == gline.cmd());
            for (const auto& [letter, axis] :
                 {
                     std::pair{'X', Axis::X},
                     std::pair{'Y', Axis::Y},
                     std::pair{'Z', Axis::Z},
                     std::pair{'E', Axis::E},
                     std::pair{'F', Axis::F},
                 })
            {
                CAPTURE(letter);
                // Presence as GCodeLine::has(char), values as the reader parses them.
                CHECK(words.has(letter) == gline.has(letter));
                REQUIRE(words.get(letter).has_value() == gline.has(axis));
                if (gline.has(axis)) {
                    CHECK(float(*words.get(letter)) == gline.value(axis));
                }
            }
        }
    );
    CHECK(parsed);
}

TEST_CASE("The parameter words have the ranges of their text", "[ModalState]")
{
    const auto texts = [](const std::string_view code)
    {
        GCodeParameterReader reader{code};
        std::vector<std::string_view> result;
        while (const std::optional<GCodeParameter> parameter{reader.next()}) {
            result.push_back(code.substr(parameter->begin, parameter->end - parameter->begin));
        }
        return result;
    };
    const std::string_view code{gcode_code_part("G1 X 20  Y10 E1 ; comment\n")};
    CHECK(code == "G1 X 20  Y10 E1 ");
    CHECK(GCodeParameterReader{code}.command_end() == 2);
    CHECK(texts(code) == std::vector<std::string_view>{"X 20", "Y10", "E1"});
    // A bare letter keeps its own word: the next parameter is not a part of it.
    CHECK(texts("G28 X Y") == std::vector<std::string_view>{"X", "Y"});
    CHECK(texts("G28 X Y Z") == std::vector<std::string_view>{"X", "Y", "Z"});
    CHECK(texts("G92 X 0 Y") == std::vector<std::string_view>{"X 0", "Y"});
    CHECK(texts("G1 X Y10 Z1") == std::vector<std::string_view>{"X", "Y10", "Z1"});
    const GCodeWords skipped{parse_gcode_words("G1 X Y10 Z1")};
    CHECK(skipped.has('Y'));
    // The reader skips the word after a bare letter looking for its value.
    CHECK_FALSE(skipped.get('Y'));
    CHECK(skipped.get('Z') == 1.);
}

TEST_CASE("The modal state follows the modes of the G-code", "[ModalState]")
{
    ModalStateScanner scanner;
    scanner.apply("G90");
    scanner.apply("M83");
    scanner.apply("T1");
    scanner.apply("G1 X10 Y20 Z0.2 F3000");
    scanner.apply("G1 X12 E0.5");
    scanner.apply("G1 E0.25");
    CHECK(scanner.state().x == 12.);
    CHECK(scanner.state().y == 20.);
    CHECK(scanner.state().z == 0.2);
    CHECK(scanner.state().e == 0.75);
    CHECK(scanner.state().f == 3000.);
    CHECK(scanner.state().tool == 1);
    CHECK(scanner.state().absolute_xyz);
    CHECK_FALSE(scanner.state().absolute_e);

    SECTION("absolute E and G92")
    {
        scanner.apply("M82");
        scanner.apply("G92 E0");
        scanner.apply("G1 X13 E2");
        CHECK(scanner.state().e == 2.);
        scanner.apply("G92 E10");
        CHECK(scanner.state().e == 10.);
    }
    SECTION("relative XYZ")
    {
        scanner.apply("M82");
        CHECK(scanner.state().absolute_e);
        scanner.apply("G91");
        CHECK_FALSE(scanner.state().absolute_e);
        scanner.apply("G1 X1 Z0.4");
        CHECK(scanner.state().x == 13.);
        CHECK(scanner.state().z == 0.6000000000000001);
        // M82 does not make E absolute while G91 is active.
        scanner.apply("M82");
        CHECK_FALSE(scanner.state().absolute_e);
        scanner.apply("G90");
        CHECK(scanner.state().absolute_e);
    }
    SECTION("G90 keeps E relative after M83, as the analyser does")
    {
        scanner.apply("G90");
        CHECK(scanner.state().absolute_xyz);
        CHECK_FALSE(scanner.state().absolute_e);
        const ModalState before{scanner.state()};
        CHECK(derive_move_kind(parse_gcode_words("G1 X20 E1"), before, false) == MoveKind::Extrude);
        scanner.apply("G1 X20 E1");
        CHECK(
            derive_move_kind(parse_gcode_words("G1 X21 E0.5"), scanner.state(), false)
            == MoveKind::Extrude
        );
        scanner.apply("G1 X21 E0.5");
        CHECK(scanner.state().e == 2.25);
    }
    SECTION("fan")
    {
        scanner.apply("M106 S128");
        CHECK(scanner.state().fan == 128.);
        scanner.apply("M106 P1 S255");
        CHECK(scanner.state().fan == 128.);
        scanner.apply("M107");
        CHECK(scanner.state().fan == 0.);
    }
    SECTION("wipe tags")
    {
        scanner.apply(";WIPE_START");
        CHECK(scanner.in_wipe());
        scanner.apply("; WIPE_END ");
        CHECK_FALSE(scanner.in_wipe());
    }
}

TEST_CASE("The move kind is derived from the line and the state before it", "[ModalState]")
{
    ModalState relative;
    relative.absolute_e = false;
    relative.x          = 1.;
    relative.z          = 0.2;
    const auto kind     = [](const char* line, const ModalState& state, const bool wipe = false)
    { return derive_move_kind(parse_gcode_words(line), state, wipe); };

    CHECK(kind("G1 X2 Y1 E0.1", relative) == MoveKind::Extrude);
    CHECK(kind("G1 X2 Y1", relative) == MoveKind::Travel);
    CHECK(kind("G1 X2 E-0.8", relative) == MoveKind::Travel);
    CHECK(kind("G1 X2 Y1 E0.1", relative, true) == MoveKind::Wipe);
    CHECK(kind("G1 E-0.8 F2100", relative) == MoveKind::Retract);
    CHECK(kind("G1 E0.8", relative) == MoveKind::Unretract);
    CHECK(kind("G1 Z0.6", relative) == MoveKind::ZHop);
    CHECK(kind("G1 Z0.1", relative) == MoveKind::Other);
    CHECK(kind("G1 X1 F600", relative) == MoveKind::Other);
    CHECK(kind("G10", relative) == MoveKind::Retract);
    CHECK(kind("G11", relative) == MoveKind::Unretract);
    CHECK(kind("M104 S200", relative) == MoveKind::Other);
    CHECK(kind("G2 X1 Y1 I1 J0 E0.5", relative) == MoveKind::Extrude);

    ModalState absolute;
    absolute.e = 5.;
    CHECK(kind("G1 X1 E5.5", absolute) == MoveKind::Extrude);
    CHECK(kind("G1 E4", absolute) == MoveKind::Retract);
    CHECK(kind("G1 X1 E5", absolute) == MoveKind::Travel);
}

TEST_CASE("The modal state index restores the state before any line", "[ModalState]")
{
    std::string text{"M83\n"};
    for (int i = 0; i < 100; ++i)
        text += (i % 10 == 0 ? "T" + std::to_string(i / 10) : "G1 X" + std::to_string(i) + " E1")
            + "\n";
    const LineView gcode{std::move(text)};

    // The reference: a full scan.
    std::vector<ModalStateScanner> reference;
    ModalStateScanner scanner;
    for (size_t i = 0; i < gcode.size(); ++i) {
        reference.push_back(scanner);
        scanner.apply(gcode[i]);
    }
    reference.push_back(scanner);

    ModalStateIndex index{gcode, 8};
    // Sequential, backwards, jumps and the end.
    for (const size_t line : {0, 1, 2, 3, 50, 49, 7, 99, 101, 0, 64, 65, 9})
        CHECK(index.before(line).state() == reference[line].state());
    CHECK(index.before(101).state().e == 90.);
    CHECK(index.before(101).state().tool == 9);
}
