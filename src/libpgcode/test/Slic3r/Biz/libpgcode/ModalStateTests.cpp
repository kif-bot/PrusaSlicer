#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Biz/libpgcode/ModalState.hpp"

#include <string>
#include <vector>

using namespace Slic3r::Biz::libpgcode;

TEST_CASE("G-code words are parsed", "[ModalState]")
{
    const GCodeWords move{parse_gcode_words("G1 X10.5 y-2 E+.25 F1800 ; perimeter\n")};
    CHECK(move.command == "G1");
    CHECK(move.is("g1"));
    CHECK(move.get('X') == 10.5);
    CHECK(move.get('Y') == -2.);
    CHECK(move.get('E') == 0.25);
    CHECK(move.get('F') == 1800.);
    CHECK_FALSE(move.has('Z'));
    CHECK(move.has_comment);
    CHECK(move.comment == " perimeter");

    const GCodeWords home{parse_gcode_words("G28 X W")};
    CHECK(home.has('X'));
    CHECK_FALSE(home.get('X'));
    CHECK(home.has('W'));

    const GCodeWords comment{parse_gcode_words(";TYPE:Perimeter")};
    CHECK(comment.command.empty());
    CHECK(comment.comment == "TYPE:Perimeter");

    const GCodeWords empty{parse_gcode_words("")};
    CHECK(empty.command.empty());
    CHECK_FALSE(empty.has_comment);

    // The first occurrence of a letter counts.
    CHECK(parse_gcode_words("G1 X1 X2").get('X') == 1.);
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
        scanner.apply("G91");
        CHECK_FALSE(scanner.state().absolute_e);
        scanner.apply("G1 X1 Z0.4");
        CHECK(scanner.state().x == 13.);
        CHECK(scanner.state().z == 0.6000000000000001);
        scanner.apply("G90");
        CHECK(scanner.state().absolute_e);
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
