#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "RoundTripFixture.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MeshBoolean.hpp"

using namespace Slic3r;
using namespace Slic3r::Tests::RoundTrip;

TEST_CASE(
    "A negative volume added after an export and import round trip is subtracted",
    "[MergeObjectVolumes]"
)
{
    Domain::Model model;
    Domain::ModelObject& import3 = chain_a_third_import(model);

    // The float rounding of the export folded slivers of the third import over their neighbours.
    REQUIRE(
        Biz::CGAL::Algorithms::MeshBoolean::cgal::
            does_self_intersect(Domain::TriangleMesh{part_in_object_coordinates(import3)})
    );
    const double imported_volume = Domain::its_volume(part_in_object_coordinates(import3));

    add_negative_volume(
        import3,
        TM::its_make_cylinder(1.7, 30.),
        offset({-12.31, -6.13, -15.}),
        "negative cylinder 3"
    );
    std::optional<Domain::TriangleMesh> merged =
        Biz::CGAL::Algorithms::merge_object_volumes(import3);

    REQUIRE(merged.has_value());
    // The cylinder of radius 1.7 mm (360 segments) through the 10 mm high part removes about 91 mm3.
    CHECK(Domain::its_volume(merged->its) == Catch::Approx(imported_volume - 91.).margin(1.));
}
