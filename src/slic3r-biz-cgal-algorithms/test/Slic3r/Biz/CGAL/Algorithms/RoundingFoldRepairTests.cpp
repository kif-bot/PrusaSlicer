#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "RoundTripFixture.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MeshBoolean.hpp"

#include <algorithm>

using namespace Slic3r;
using namespace Slic3r::Tests::RoundTrip;
namespace cgal = Slic3r::Biz::CGAL::Algorithms::MeshBoolean::cgal;

namespace {

/// A closed cube whose corner (10, 10, 10) is pushed through its bottom face: a self-intersection
/// far bigger than a rounding fold.
indexed_triangle_set pierced_cube()
{
    indexed_triangle_set its = TM::its_make_cube(10., 10., 10.);
    auto corner =
        std::ranges::max_element(its.vertices, {}, [](const Domain::Vec3f& v) { return v.sum(); });
    corner->z() = -5.f;
    return its;
}

} // namespace

TEST_CASE("Repairing the rounding folds keeps the volume", "[MeshBoolean]")
{
    Domain::Model model;
    indexed_triangle_set its = part_in_object_coordinates(chain_a_third_import(model));
    REQUIRE(cgal::does_self_intersect(TM::construct(its)));
    const double volume = Domain::its_volume(its);

    REQUIRE(cgal::repair_rounding_folds(its));

    CHECK_FALSE(cgal::does_self_intersect(TM::construct(its)));
    CHECK(Domain::its_volume(its) == Catch::Approx(volume).epsilon(1e-4));
}

TEST_CASE("A mesh that really intersects itself is not changed by the repair", "[MeshBoolean]")
{
    indexed_triangle_set its = pierced_cube();
    REQUIRE(cgal::does_self_intersect(TM::construct(its)));
    const indexed_triangle_set original = its;

    CHECK_FALSE(cgal::repair_rounding_folds(its));

    CHECK(its.vertices == original.vertices);
    CHECK(its.indices == original.indices);
}

TEST_CASE("An empty or open mesh is not changed by the repair", "[MeshBoolean]")
{
    indexed_triangle_set empty;
    CHECK_FALSE(cgal::repair_rounding_folds(empty));
    CHECK(empty.empty());

    indexed_triangle_set open = TM::its_make_cube(10., 10., 10.);
    open.indices.pop_back();
    const indexed_triangle_set original = open;
    CHECK_FALSE(cgal::repair_rounding_folds(open));
    CHECK(open.indices == original.indices);
}

TEST_CASE("The merge reports the volume whose mesh intersects itself", "[MergeObjectVolumes]")
{
    Domain::Model model;
    Domain::ModelObject& object =
        add_imported_object(model, TM::construct(pierced_cube()), "pierced");
    add_negative_volume(
        object,
        TM::its_make_cylinder(1., 20.),
        offset({0., 0., -10.}),
        "negative cylinder"
    );

    std::vector<std::string> rejected;
    CHECK_FALSE(Biz::CGAL::Algorithms::merge_object_volumes(object, &rejected).has_value());
    CHECK(rejected == std::vector<std::string>{"pierced"});
}
