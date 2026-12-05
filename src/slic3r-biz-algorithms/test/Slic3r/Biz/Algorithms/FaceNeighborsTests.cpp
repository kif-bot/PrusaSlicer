#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <numeric>
#include <set>
#include <vector>

using namespace Slic3r;
using Domain::Index3;
using Domain::Vec3f;

namespace TriMesh = Biz::Algorithms::TriangleMesh;

namespace {

/**
 * @brief A mesh given by its facets in a fixed (logical) order, which the tests store in various orders.
 */
struct FacetList
{
    std::vector<Vec3f> vertices;
    std::vector<Index3> facets;
};

int add_vertex(FacetList& mesh, const Vec3f& vertex)
{
    mesh.vertices.push_back(vertex);
    return static_cast<int>(mesh.vertices.size()) - 1;
}

/**
 * @brief Adds the four facets of the tetrahedron with the given vertex indices, oriented outwards.
 */
void add_tetrahedron(FacetList& mesh, const std::array<int, 4>& corners)
{
    Vec3f centroid = Vec3f::Zero();
    for (const int corner : corners) {
        centroid += mesh.vertices[corner] / 4.f;
    }
    for (int omitted = 0; omitted < 4; ++omitted) {
        std::array<int, 3> facet{};
        int count = 0;
        for (int i = 0; i < 4; ++i) {
            if (i != omitted) {
                facet[count++] = corners[i];
            }
        }
        const Vec3f& a     = mesh.vertices[facet[0]];
        const Vec3f& b     = mesh.vertices[facet[1]];
        const Vec3f& c     = mesh.vertices[facet[2]];
        const Vec3f normal = (b - a).cross(c - a);
        if (normal.dot((a + b + c) / 3.f - centroid) < 0.f) {
            std::swap(facet[1], facet[2]);
        }
        mesh.facets.push_back({facet[0], facet[1], facet[2]});
    }
}

/**
 * @brief Tetrahedra sharing the edge from (0, 0, 0) to (0, 0, 10), each occupying a narrow wedge
 * around the edge in the direction of the given angle (in degrees).
 */
FacetList tetrahedra_around_edge(const std::vector<float>& directions)
{
    FacetList mesh;
    const int bottom = add_vertex(mesh, Vec3f{0.f, 0.f, 0.f});
    const int top    = add_vertex(mesh, Vec3f{0.f, 0.f, 10.f});
    for (const float direction : directions) {
        const float angle = direction * std::numbers::pi_v<float> / 180.f;
        const Vec3f radial{std::cos(angle), std::sin(angle), 0.f};
        const Vec3f tangent{-std::sin(angle), std::cos(angle), 0.f};
        const int left  = add_vertex(mesh, 10.f * radial - 3.f * tangent + Vec3f{0.f, 0.f, 5.f});
        const int right = add_vertex(mesh, 10.f * radial + 3.f * tangent + Vec3f{0.f, 0.f, 5.f});
        add_tetrahedron(mesh, {bottom, top, left, right});
    }
    return mesh;
}

/**
 * @brief Two tetrahedra touching only at the vertex (0, 0, 0).
 */
FacetList tetrahedra_sharing_vertex()
{
    FacetList mesh;
    const int apex = add_vertex(mesh, Vec3f{0.f, 0.f, 0.f});
    for (const float side : {1.f, -1.f}) {
        const int a = add_vertex(mesh, Vec3f{side * 10.f, 0.f, 0.f});
        const int b = add_vertex(mesh, Vec3f{side * 10.f, 10.f, 0.f});
        const int c = add_vertex(mesh, Vec3f{side * 10.f, 5.f, 10.f});
        add_tetrahedron(mesh, {apex, a, b, c});
    }
    return mesh;
}

/**
 * @brief Two cubes, one on top of the other, sharing the vertices and the triangulation of the
 * square where they touch. The coincident facets of that square lie in the same plane, so the
 * facets around its edges have equal angles.
 */
FacetList cubes_sharing_face()
{
    indexed_triangle_set lower = TriMesh::its_make_cube(10., 10., 10.);
    indexed_triangle_set upper = lower;
    for (Vec3f& vertex : upper.vertices) {
        vertex.z() += 10.f;
    }
    Domain::its_merge(lower, upper);
    TriMesh::its_merge_vertices(lower);
    return FacetList{lower.vertices, lower.indices};
}

FacetList reversed_facets(FacetList mesh, const std::vector<size_t>& facets)
{
    for (const size_t facet : facets) {
        std::swap(mesh.facets[facet][1], mesh.facets[facet][2]);
    }
    return mesh;
}

/**
 * @brief Stores the facets of the mesh in the given order: facet i of the result is the logical
 * facet order[i].
 */
indexed_triangle_set ordered(const FacetList& mesh, const std::vector<size_t>& order)
{
    indexed_triangle_set its;
    its.vertices = mesh.vertices;
    for (const size_t facet : order) {
        its.indices.push_back(mesh.facets[facet]);
    }
    return its;
}

std::vector<size_t> identity_order(const size_t count)
{
    std::vector<size_t> order(count);
    std::iota(order.begin(), order.end(), size_t{0});
    return order;
}

/**
 * @brief Facet orders to test: the logical order, its reverse, its rotations and a few interleavings.
 */
std::vector<std::vector<size_t>> sample_orders(const size_t count)
{
    std::vector<std::vector<size_t>> orders;
    const std::vector<size_t> identity = identity_order(count);
    for (size_t shift = 0; shift < count; ++shift) {
        std::vector<size_t> order = identity;
        std::rotate(order.begin(), order.begin() + shift, order.end());
        orders.push_back(order);
        std::reverse(order.begin(), order.end());
        orders.push_back(order);
    }
    for (size_t stride : {3, 5, 7, 11}) {
        if (std::gcd(stride, count) != 1) {
            continue;
        }
        std::vector<size_t> order;
        for (size_t i = 0; i < count; ++i) {
            order.push_back(i * stride % count);
        }
        orders.push_back(order);
    }
    return orders;
}

using Partition = std::set<std::set<size_t>>;

/**
 * @brief The connected components found by Split, as sets of logical facet indices.
 */
Partition split_partition(const FacetList& mesh, const std::vector<size_t>& order)
{
    const Domain::TriangleMesh triangle_mesh = TriMesh::construct(ordered(mesh, order));
    Partition partition;
    for (const TriMesh::TriangleMeshWithSourceFacets& component :
         TriMesh::split_to_components(triangle_mesh))
    {
        std::set<size_t> facets;
        for (const TriMesh::SourceFacet& source : component.source_facets) {
            facets.insert(order[source.index]);
        }
        partition.insert(facets);
    }
    return partition;
}

/**
 * @brief Partition of the logical facets into consecutive groups of the given size.
 */
Partition consecutive_groups(const size_t facet_count, const size_t group_size)
{
    Partition partition;
    for (size_t first = 0; first < facet_count; first += group_size) {
        std::set<size_t> group;
        for (size_t i = first; i < first + group_size; ++i) {
            group.insert(i);
        }
        partition.insert(group);
    }
    return partition;
}

/**
 * @brief Checks that the neighbor index is symmetric and that each neighbor shares the edge.
 */
void check_neighbors_consistent(
    const indexed_triangle_set& its,
    const std::vector<Index3>& neighbors,
    const bool opposite_only
)
{
    REQUIRE(neighbors.size() == its.indices.size());
    for (size_t facet = 0; facet < neighbors.size(); ++facet) {
        for (int edge = 0; edge < 3; ++edge) {
            const int neighbor = neighbors[facet][edge];
            if (neighbor < 0) {
                continue;
            }
            CHECK(size_t(neighbor) != facet);
            const Domain::Index2 shared = TriMesh::its_triangle_edge(its.indices[facet], edge);
            const int opposite          = TriMesh::its_triangle_edge_index(
                its.indices[neighbor],
                Domain::Index2{shared[1], shared[0]}
            );
            const int same = TriMesh::its_triangle_edge_index(its.indices[neighbor], shared);
            if (opposite_only) {
                REQUIRE(opposite >= 0);
            } else {
                REQUIRE((opposite >= 0 || same >= 0));
            }
            const int back_edge = opposite >= 0 ? opposite : same;
            CHECK(neighbors[neighbor][back_edge] == int(facet));
        }
    }
}

} // namespace

TEST_CASE(
    "Shells touching along an edge are separate parts for any facet order",
    "[its][face_neighbors]"
)
{
    const FacetList mesh      = tetrahedra_around_edge({0.f, 180.f});
    std::vector<size_t> order = identity_order(mesh.facets.size());
    const Partition expected  = consecutive_groups(mesh.facets.size(), 4);

    // All the orders of the eight facets.
    size_t orders_checked = 0;
    do {
        const indexed_triangle_set its        = ordered(mesh, order);
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        REQUIRE(stats.number_of_parts == 2);
        REQUIRE(stats.open_edges == 0);
        REQUIRE(TriMesh::its_number_of_patches(its) == 2);
        ++orders_checked;
    } while (std::next_permutation(order.begin(), order.end()));
    CHECK(orders_checked == 40320);

    for (const std::vector<size_t>& sample : sample_orders(mesh.facets.size())) {
        const indexed_triangle_set its = ordered(mesh, sample);
        check_neighbors_consistent(its, TriMesh::its_face_neighbors(its), true);
        CHECK(TriMesh::its_face_neighbors(its) == TriMesh::its_face_neighbors_par(its));
        CHECK(TriMesh::its_is_splittable(its));
        CHECK(split_partition(mesh, sample) == expected);
    }
}

TEST_CASE("Split separates shells touching along an edge", "[its][face_neighbors][its_split]")
{
    const FacetList mesh = tetrahedra_around_edge({0.f, 180.f});
    // Facets of the two tetrahedra interleaved.
    const std::vector<size_t> order{0, 4, 1, 5, 2, 6, 3, 7};
    const Domain::TriangleMesh triangle_mesh = TriMesh::construct(ordered(mesh, order));

    const std::vector<Domain::TriangleMesh> parts = TriMesh::split(triangle_mesh);
    REQUIRE(parts.size() == 2);
    for (const Domain::TriangleMesh& part : parts) {
        CHECK(part.its.indices.size() == 4);
        CHECK(part.stats().number_of_parts == 1);
        CHECK(part.stats().open_edges == 0);
        CHECK_THAT(part.stats().volume, Catch::Matchers::WithinRel(100.f, 1e-4f));
    }
    CHECK(TriMesh::its_split(ordered(mesh, order)).size() == 2);
}

TEST_CASE(
    "Three shells around one edge are separate parts for any facet order",
    "[its][face_neighbors]"
)
{
    const FacetList mesh     = tetrahedra_around_edge({0.f, 120.f, 240.f});
    const Partition expected = consecutive_groups(mesh.facets.size(), 4);
    for (const std::vector<size_t>& order : sample_orders(mesh.facets.size())) {
        const indexed_triangle_set its        = ordered(mesh, order);
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        CHECK(stats.number_of_parts == 3);
        CHECK(stats.open_edges == 0);
        check_neighbors_consistent(its, TriMesh::its_face_neighbors(its), true);
        CHECK(split_partition(mesh, order) == expected);
    }
}

TEST_CASE(
    "Shells touching at a vertex are separate parts for any facet order",
    "[its][face_neighbors]"
)
{
    const FacetList mesh     = tetrahedra_sharing_vertex();
    const Partition expected = consecutive_groups(mesh.facets.size(), 4);
    for (const std::vector<size_t>& order : sample_orders(mesh.facets.size())) {
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(ordered(mesh, order));
        CHECK(stats.number_of_parts == 2);
        CHECK(stats.open_edges == 0);
        CHECK(split_partition(mesh, order) == expected);
    }
}

TEST_CASE(
    "Shells sharing a face with coincident facets are separate parts",
    "[its][face_neighbors]"
)
{
    const FacetList mesh = cubes_sharing_face();
    REQUIRE(mesh.facets.size() == 24);
    const Partition expected = consecutive_groups(mesh.facets.size(), 12);
    for (const std::vector<size_t>& order : sample_orders(mesh.facets.size())) {
        const indexed_triangle_set its        = ordered(mesh, order);
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        CHECK(stats.number_of_parts == 2);
        CHECK(stats.open_edges == 0);
        check_neighbors_consistent(its, TriMesh::its_face_neighbors(its), true);
        CHECK(split_partition(mesh, order) == expected);
    }
}

TEST_CASE(
    "An inverted shell touching another shell along an edge is a separate part",
    "[its][face_neighbors]"
)
{
    // The facets of the second tetrahedron face inwards, so the orientations around the shared
    // edge do not alternate.
    const FacetList mesh     = reversed_facets(tetrahedra_around_edge({0.f, 180.f}), {4, 5, 6, 7});
    const Partition expected = consecutive_groups(mesh.facets.size(), 4);
    for (const std::vector<size_t>& order : sample_orders(mesh.facets.size())) {
        const indexed_triangle_set its        = ordered(mesh, order);
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        CHECK(stats.number_of_parts == 2);
        CHECK(stats.open_edges == 0);
        check_neighbors_consistent(its, TriMesh::its_face_neighbors(its), true);
        CHECK(split_partition(mesh, order) == expected);
    }
}

TEST_CASE("Open edges of manifold meshes do not depend on the facet order", "[its][face_neighbors]")
{
    const indexed_triangle_set cube = TriMesh::its_make_cube(10., 10., 10.);
    const FacetList closed{cube.vertices, cube.indices};
    FacetList open = closed;
    open.facets.pop_back();

    for (const std::vector<size_t>& order : sample_orders(closed.facets.size())) {
        const indexed_triangle_set its = ordered(closed, order);
        CHECK(TriMesh::its_num_open_edges(its) == 0);
        CHECK(TriMesh::calculate_stats(its).open_edges == 0);
        check_neighbors_consistent(its, TriMesh::its_face_neighbors(its), true);
    }
    for (const std::vector<size_t>& order : sample_orders(open.facets.size())) {
        const indexed_triangle_set its = ordered(open, order);
        CHECK(TriMesh::its_num_open_edges(its) == 3);
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        CHECK(stats.open_edges == 3);
        CHECK(stats.number_of_parts == 1);
    }

    const indexed_triangle_set sphere = TriMesh::its_make_sphere(10., 2. * std::numbers::pi / 100.);
    CHECK(TriMesh::its_num_open_edges(sphere) == 0);
    CHECK(TriMesh::its_face_neighbors(sphere) == TriMesh::its_face_neighbors_par(sphere));
    check_neighbors_consistent(sphere, TriMesh::its_face_neighbors(sphere), true);
    CHECK(TriMesh::calculate_stats(sphere).number_of_parts == 1);
}

TEST_CASE(
    "A facet with an inconsistent orientation stays connected to its mesh",
    "[its][face_neighbors]"
)
{
    const indexed_triangle_set cube = TriMesh::its_make_cube(10., 10., 10.);
    const FacetList mesh            = reversed_facets(FacetList{cube.vertices, cube.indices}, {5});

    for (const std::vector<size_t>& order : sample_orders(mesh.facets.size())) {
        const indexed_triangle_set its = ordered(mesh, order);
        // The reversed facet is no neighbor in the orientation consistent neighbor index ...
        CHECK(TriMesh::its_num_open_edges(its) == 6);
        check_neighbors_consistent(its, TriMesh::its_face_neighbors(its), true);
        // ... but it still belongs to the same part.
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        CHECK(stats.open_edges == 6);
        CHECK(stats.number_of_parts == 1);
        CHECK(split_partition(mesh, order).size() == 1);
    }
}

TEST_CASE(
    "Repair on import pairs the facets around an edge independently of their order",
    "[its][face_neighbors][admesh]"
)
{
    const FacetList mesh = tetrahedra_around_edge({0.f, 180.f});
    for (const std::vector<size_t>& order : sample_orders(mesh.facets.size())) {
        std::vector<stl_facet> facets;
        for (const size_t facet : order) {
            stl_facet stl_facet{};
            for (int i = 0; i < 3; ++i) {
                stl_facet.vertex[i] = mesh.vertices[mesh.facets[facet][i]];
            }
            stl_facet.normal =
                (stl_facet.vertex[1] - stl_facet.vertex[0])
                    .cross(stl_facet.vertex[2] - stl_facet.vertex[0])
                    .normalized();
            facets.push_back(stl_facet);
        }
        const Domain::TriangleMesh repaired = TriMesh::construct(std::move(facets), true);
        CHECK(repaired.stats().number_of_parts == 2);
        CHECK(repaired.stats().open_edges == 0);
        // No tetrahedron was turned inside out by the repair.
        CHECK_THAT(repaired.stats().volume, Catch::Matchers::WithinRel(200.f, 1e-4f));
        CHECK(TriMesh::split(repaired).size() == 2);
    }
}
