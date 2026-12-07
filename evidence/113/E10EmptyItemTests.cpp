#include <catch2/catch_test_macros.hpp>
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Biz/Arrange/ArrangeItem.hpp"
#include "Slic3r/Biz/Arrange/Settings.hpp"

using Slic3r::Biz::Algorithms::Scaling::scaled;
using namespace Slic3r::Biz::Arrange;
using Slic3r::Domain::ElementRef;
using Slic3r::Domain::Vec2crd;

TEST_CASE("An arrange item of an empty outline does not abort", "[Arrange][E10]")
{
    const Settings settings{.scaled_offset = scaled(3.0)};
    // The outline of an object with nothing above the bed.
    const InputShape empty{ElementRef{1, 2}, {}};
    const ArrangeItem item{empty, settings};
    SUCCEED("constructed");
}

TEST_CASE("An arrange item of an outline thinner than the tolerance does not abort", "[Arrange][E10]")
{
    const Settings settings;
    const InputShape sliver{ElementRef{5, 6}, {{Vec2crd{0, 0}, Vec2crd{scaled(10.0), 0}, Vec2crd{0, 1}}}};
    const ArrangeItem item{sliver, settings};
    SUCCEED("constructed");
}
