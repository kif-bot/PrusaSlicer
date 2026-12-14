#include "Slic3r/Biz/Algorithms/LengthUnit.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace LengthUnit = Slic3r::Biz::Algorithms::LengthUnit;
using LengthUnit::Unit;
using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;

// Fork issue #246: the unit of an STL or OBJ was guessed from the volume, so a small part
// modelled in millimeters was offered the inch conversion and a part in meters larger than
// 10 cm was offered the inch conversion, never the meter one.
TEST_CASE("The unit of a mesh is guessed from its largest extent", "[algorithms][LengthUnit]")
{
    SECTION("a 2 mm cube is in millimeters")
    {
        CHECK(LengthUnit::guess(make_cube(2., 2., 2.)) == Unit::Millimeter);
    }
    SECTION("a thin part is not guessed from its small volume")
    {
        // 30 x 30 x 0.005: volume 0.0045, a plate of 30 mm.
        CHECK(LengthUnit::guess(make_cube(30., 30., 0.005)) == Unit::Millimeter);
    }
    SECTION("a 0.25 part is in inches")
    {
        // The part of #247: about 0.25 across, 6.35 mm in inches.
        CHECK(LengthUnit::guess(make_cube(0.25, 0.2, 0.1)) == Unit::Inch);
    }
    SECTION("a 0.2 cube is in inches")
    {
        // 5.08 mm in inches; 200 mm in meters is offered by the dialog.
        CHECK(LengthUnit::guess(make_cube(0.2, 0.2, 0.2)) == Unit::Inch);
    }
    SECTION("a 1.5 mm cube is guessed in inches")
    {
        // Below 2 units the dialog pre-selects inches; millimeters stay one click away.
        CHECK(LengthUnit::guess(make_cube(1.5, 1.5, 1.5)) == Unit::Inch);
    }
    SECTION("a 0.05 cube is in meters")
    {
        CHECK(LengthUnit::guess(make_cube(0.05, 0.05, 0.05)) == Unit::Meter);
    }
    SECTION("a flat part is guessed from its outline")
    {
        CHECK(LengthUnit::guess(make_cube(0.05, 0.05, 0.)) == Unit::Meter);
    }
}

TEST_CASE("The unit guess changes at the documented extents", "[algorithms][LengthUnit]")
{
    CHECK(LengthUnit::guess(LengthUnit::MAX_EXTENT_METERS * 0.999) == Unit::Meter);
    CHECK(LengthUnit::guess(LengthUnit::MAX_EXTENT_METERS) == Unit::Inch);
    CHECK(LengthUnit::guess(LengthUnit::MAX_EXTENT_INCHES * 0.999) == Unit::Inch);
    CHECK(LengthUnit::guess(LengthUnit::MAX_EXTENT_INCHES) == Unit::Millimeter);
    CHECK(LengthUnit::guess(250.) == Unit::Millimeter);
    // Nothing to guess from.
    CHECK(LengthUnit::guess(0.) == Unit::Millimeter);
    CHECK(LengthUnit::guess(Slic3r::Domain::BoundingBox3d{}) == Unit::Millimeter);
}

TEST_CASE("The unit guess of a mesh changes at the documented extents", "[algorithms][LengthUnit]")
{
    const double below_meters = LengthUnit::MAX_EXTENT_METERS * 0.999;
    const double below_inches = LengthUnit::MAX_EXTENT_INCHES * 0.999;
    CHECK(LengthUnit::guess(make_cube(below_meters, below_meters, below_meters)) == Unit::Meter);
    CHECK(LengthUnit::guess(make_cube(LengthUnit::MAX_EXTENT_METERS, 0.01, 0.01)) == Unit::Inch);
    CHECK(LengthUnit::guess(make_cube(below_inches, below_inches, below_inches)) == Unit::Inch);
    CHECK(
        LengthUnit::guess(make_cube(LengthUnit::MAX_EXTENT_INCHES, 0.1, 0.1)) == Unit::Millimeter
    );
}

TEST_CASE("Millimeters per unit", "[algorithms][LengthUnit]")
{
    CHECK(LengthUnit::millimeters_per_unit(Unit::Millimeter) == 1.);
    CHECK(LengthUnit::millimeters_per_unit(Unit::Inch) == 25.4);
    CHECK(LengthUnit::millimeters_per_unit(Unit::Meter) == 1000.);
}
