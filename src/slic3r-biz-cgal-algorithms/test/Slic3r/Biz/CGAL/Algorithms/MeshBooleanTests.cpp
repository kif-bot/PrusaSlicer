#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MeshBoolean.hpp"

using namespace Slic3r;
namespace MeshBoolean = Biz::CGAL::Algorithms::MeshBoolean;
using Catch::Approx;

namespace {

/**
 * @brief A closed cube of the given size with vertices that no face references, as found in
 * meshes imported from other applications: one before the referenced vertices, one between them
 * and one at the position of a referenced vertex.
 */
indexed_triangle_set cube_with_unreferenced_vertices(const double size)
{
    indexed_triangle_set its = Biz::Algorithms::TriangleMesh::its_make_cube(size, size, size);

    its.vertices.insert(its.vertices.begin() + 4, Domain::Vec3f{20.f, 20.f, 20.f});
    its.vertices.insert(its.vertices.begin(), Domain::Vec3f{5.f, 5.f, 5.f});
    for (Domain::Index3& face : its.indices) {
        for (int& vertex_index : face) {
            vertex_index += vertex_index >= 4 ? 2 : 1;
        }
    }
    its.vertices.emplace_back(its.vertices[its.indices.front()[0]]);

    return its;
}

} // namespace

TEST_CASE(
    "CGAL mesh of a closed mesh with unreferenced vertices bounds a volume",
    "[CGAL][MeshBoolean]"
)
{
    const indexed_triangle_set its = cube_with_unreferenced_vertices(10.);
    REQUIRE(its.vertices.size() == 11);

    const MeshBoolean::cgal::CGALMeshPtr cgal_mesh = MeshBoolean::cgal::triangle_mesh_to_cgal(its);
    REQUIRE(cgal_mesh);
    CHECK_FALSE(MeshBoolean::cgal::empty(*cgal_mesh));
    CHECK_FALSE(MeshBoolean::cgal::does_self_intersect(*cgal_mesh));
    // An unreferenced vertex has no halfedge, CGAL dereferenced it here and crashed.
    CHECK(MeshBoolean::cgal::does_bound_a_volume(*cgal_mesh));

    const indexed_triangle_set round_trip =
        MeshBoolean::cgal::cgal_to_indexed_triangle_set(*cgal_mesh);
    CHECK(round_trip.vertices.size() == 8);
    CHECK(round_trip.indices.size() == its.indices.size());
    CHECK(Domain::its_volume(round_trip) == Approx(1000.));
}

TEST_CASE("CGAL difference of meshes with unreferenced vertices", "[CGAL][MeshBoolean]")
{
    indexed_triangle_set outer = cube_with_unreferenced_vertices(10.);
    indexed_triangle_set inner = cube_with_unreferenced_vertices(5.);
    for (Domain::Vec3f& vertex : inner.vertices) {
        vertex += Domain::Vec3f{2.5f, 2.5f, 2.5f};
    }

    MeshBoolean::cgal::minus(outer, inner);

    CHECK(Domain::its_volume(outer) == Approx(875.));
}
