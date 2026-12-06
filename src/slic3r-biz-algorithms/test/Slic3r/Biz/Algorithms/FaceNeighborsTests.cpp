#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <random>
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
 * @brief Two tetrahedra on the edge from (0, 0, 0) to (0, 0, 10) overlapping near the edge. Their facets
 * with the vertex (10, 0, 5) coincide, but each tetrahedron has its own vertex there, so the facets belong
 * to different indexed vertex fans.
 */
FacetList tetrahedra_with_coincident_facets()
{
    FacetList mesh;
    const int bottom = add_vertex(mesh, Vec3f{0.f, 0.f, 0.f});
    const int top    = add_vertex(mesh, Vec3f{0.f, 0.f, 10.f});
    const int first  = add_vertex(mesh, Vec3f{10.f, 0.f, 5.f});
    add_tetrahedron(mesh, {bottom, top, first, add_vertex(mesh, Vec3f{10.f, 2.f, 5.f})});
    const int second = add_vertex(mesh, Vec3f{10.f, 0.f, 5.f});
    add_tetrahedron(mesh, {bottom, top, second, add_vertex(mesh, Vec3f{10.f, 4.f, 5.f})});
    return mesh;
}

/**
 * @brief Two tetrahedra sharing the oblique edge from (0, 0, 0) to (1, 1, 1). A facet of each lies in the
 * same plane on the same side of the edge (their opposite vertices differ by the edge vector), so the two
 * facets have exactly equal angles around the edge.
 */
FacetList tetrahedra_with_coplanar_facets()
{
    FacetList mesh;
    const int origin = add_vertex(mesh, Vec3f{0.f, 0.f, 0.f});
    const int end    = add_vertex(mesh, Vec3f{1.f, 1.f, 1.f});
    add_tetrahedron(
        mesh,
        {origin,
         end,
         add_vertex(mesh, Vec3f{-8.f, 4.f, 2.f}),
         add_vertex(mesh, Vec3f{-3.f, -2.f, 3.f})}
    );
    add_tetrahedron(
        mesh,
        {origin,
         end,
         add_vertex(mesh, Vec3f{-2.f, -1.f, 4.f}),
         add_vertex(mesh, Vec3f{3.f, -7.f, 5.f})}
    );
    return mesh;
}

/**
 * @brief Two thin wedges on the edge from (0, 0, 0) to (0, 0, 10), on opposite sides of the edge. The
 * directions of the facets of each wedge differ by about 1e-17 radians, so their angles round to the same
 * double. Each wedge is opened by its first facet and closed by its second facet in the order of
 * increasing angle around the edge (directed upwards).
 */
FacetList thin_wedges()
{
    FacetList mesh;
    const int bottom = add_vertex(mesh, Vec3f{0.f, 0.f, 0.f});
    const int top    = add_vertex(mesh, Vec3f{0.f, 0.f, 10.f});
    for (const float side : {1.f, -1.f}) {
        const int opening = add_vertex(mesh, Vec3f{side * 1e-16f, side * 10.f, 5.f});
        const int closing = add_vertex(mesh, Vec3f{0.f, side * 10.f, 5.f});
        // A closed shell: the facet closing the wedge runs upwards along the edge.
        mesh.facets.push_back({top, bottom, opening});
        mesh.facets.push_back({bottom, top, closing});
        mesh.facets.push_back({closing, top, opening});
        mesh.facets.push_back({bottom, closing, opening});
    }
    return mesh;
}

/**
 * @brief Adds an outward tetrahedron far from the other shells, so that the total volume of a mesh with
 * reversed shells stays positive and the repair does not reverse all its facets.
 */
FacetList with_far_tetrahedron(FacetList mesh)
{
    add_tetrahedron(
        mesh,
        {add_vertex(mesh, Vec3f{100.f, 0.f, 0.f}),
         add_vertex(mesh, Vec3f{130.f, 0.f, 0.f}),
         add_vertex(mesh, Vec3f{100.f, 30.f, 0.f}),
         add_vertex(mesh, Vec3f{100.f, 0.f, 30.f})}
    );
    return mesh;
}

std::vector<size_t> all_facets(const FacetList& mesh)
{
    std::vector<size_t> facets(mesh.facets.size());
    std::iota(facets.begin(), facets.end(), size_t{0});
    return facets;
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
 * @brief Checks that each neighbor shares the edge. The orientation consistent index must be symmetric, in the other
 * one the neighbors across an edge may form a cycle (copies of a facet with their partners).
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
                CHECK(neighbors[neighbor][opposite] == int(facet));
                continue;
            }
            REQUIRE((opposite >= 0 || same >= 0));
            // Following the neighbors across the edge leads back to the facet.
            size_t current   = facet;
            int current_edge = edge;
            for (size_t step = 0; step < its.indices.size(); ++step) {
                const int next = neighbors[current][current_edge];
                REQUIRE(next >= 0);
                const int next_edge = std::max(
                    TriMesh::its_triangle_edge_index(
                        its.indices[next],
                        Domain::Index2{shared[1], shared[0]}
                    ),
                    TriMesh::its_triangle_edge_index(its.indices[next], shared)
                );
                REQUIRE(next_edge >= 0);
                current      = size_t(next);
                current_edge = next_edge;
                if (current == facet) {
                    break;
                }
            }
            CHECK(current == facet);
        }
    }
}

/**
 * @brief sample_orders() and random permutations of the facets.
 */
std::vector<std::vector<size_t>> test_orders(const size_t count)
{
    std::vector<std::vector<size_t>> orders = sample_orders(count);
    for (unsigned seed = 1; seed <= 16; ++seed) {
        std::mt19937 generator(seed);
        std::vector<size_t> order = identity_order(count);
        std::shuffle(order.begin(), order.end(), generator);
        orders.push_back(order);
    }
    return orders;
}

/**
 * @brief The connected components of a face neighbor index, as sets of logical facet indices.
 */
Partition index_partition(const std::vector<Index3>& neighbors, const std::vector<size_t>& order)
{
    Partition partition;
    std::vector<bool> visited(neighbors.size(), false);
    for (size_t seed = 0; seed < neighbors.size(); ++seed) {
        if (visited[seed]) {
            continue;
        }
        std::set<size_t> component;
        std::vector<size_t> stack{seed};
        visited[seed] = true;
        while (!stack.empty()) {
            const size_t facet = stack.back();
            stack.pop_back();
            component.insert(order[facet]);
            for (const int neighbor : neighbors[facet]) {
                if (neighbor >= 0 && !visited[size_t(neighbor)]) {
                    visited[size_t(neighbor)] = true;
                    stack.push_back(size_t(neighbor));
                }
            }
        }
        partition.insert(component);
    }
    return partition;
}

std::vector<stl_facet> stl_facets(const FacetList& mesh, const std::vector<size_t>& order)
{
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
    return facets;
}

/// A facet given by the coordinates of its vertices, starting with the lowest vertex.
using FacetGeometry = std::array<float, 9>;
/// The facets of each part of a mesh.
using GeometricPartition = std::multiset<std::multiset<FacetGeometry>>;

/**
 * @brief The parts found by Split described by their geometry only.
 */
GeometricPartition geometric_partition(const Domain::TriangleMesh& mesh)
{
    GeometricPartition partition;
    for (const TriMesh::TriangleMeshWithSourceFacets& component :
         TriMesh::split_to_components(mesh))
    {
        std::multiset<FacetGeometry> facets;
        for (const Index3& face : component.mesh.its.indices) {
            std::array<FacetGeometry, 3> rotations{};
            for (int rotation = 0; rotation < 3; ++rotation) {
                for (int i = 0; i < 3; ++i) {
                    const Vec3f& vertex = component.mesh.its.vertices[face[(rotation + i) % 3]];
                    for (int axis = 0; axis < 3; ++axis) {
                        rotations[rotation][3 * i + axis] = vertex[axis];
                    }
                }
            }
            facets.insert(*std::min_element(rotations.begin(), rotations.end()));
        }
        partition.insert(facets);
    }
    return partition;
}

/**
 * @brief Checks the parts of the mesh stored in many facet orders: the parts found in the neighbor indices
 * of both builders, the part count of the mesh statistics and Split, and after the repair on import the part
 * count and the Split result.
 * @param expected The parts as sets of logical facet indices.
 * @param open_edges The expected number of open edges.
 * @param repaired_parts The expected number of parts after the repair on import.
 */
void check_parts_for_any_facet_order(
    const FacetList& mesh,
    const Partition& expected,
    const size_t open_edges,
    const size_t repaired_parts
)
{
    std::optional<GeometricPartition> repaired_reference;
    for (const std::vector<size_t>& order : test_orders(mesh.facets.size())) {
        CAPTURE(order);
        const indexed_triangle_set its = ordered(mesh, order);

        const std::vector<Index3> any =
            TriMesh::its_face_neighbors(its, TriMesh::NeighborOrientation::Any);
        const std::vector<Index3> any_par =
            TriMesh::its_face_neighbors_par(its, TriMesh::NeighborOrientation::Any);
        CHECK(any == any_par);
        CHECK(index_partition(any, order) == expected);
        CHECK(index_partition(any_par, order) == expected);
        check_neighbors_consistent(its, any, false);

        const std::vector<Index3> opposite = TriMesh::its_face_neighbors(its);
        CHECK(opposite == TriMesh::its_face_neighbors_par(its));
        check_neighbors_consistent(its, opposite, true);

        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        CHECK(stats.number_of_parts == expected.size());
        CHECK(stats.open_edges == open_edges);
        CHECK(TriMesh::its_number_of_patches(its) == expected.size());
        CHECK(TriMesh::its_is_splittable(its) == (expected.size() > 1));
        CHECK(split_partition(mesh, order) == expected);

        const Domain::TriangleMesh repaired = TriMesh::construct(stl_facets(mesh, order), true);
        CHECK(repaired.stats().number_of_parts == repaired_parts);
        const GeometricPartition repaired_parts_geometry = geometric_partition(repaired);
        CHECK(repaired_parts_geometry.size() == repaired_parts);
        if (!repaired_reference) {
            repaired_reference = repaired_parts_geometry;
        } else {
            CHECK(repaired_parts_geometry == *repaired_reference);
        }
    }
}

/**
 * @brief The facets of the mesh sharing the edge between the two vertices, as seen by pair_edge_facets().
 * @param facet_ids Output, the logical index of each of the facets.
 */
std::vector<TriMesh::EdgeFacet> facets_around_edge(
    const FacetList& mesh,
    const int first,
    const int second,
    std::vector<size_t>& facet_ids
)
{
    std::vector<TriMesh::EdgeFacet> facets;
    for (size_t facet = 0; facet < mesh.facets.size(); ++facet) {
        const Index3& face   = mesh.facets[facet];
        const int first_idx  = TriMesh::its_triangle_vertex_index(face, first);
        const int second_idx = TriMesh::its_triangle_vertex_index(face, second);
        if (first_idx < 0 || second_idx < 0) {
            continue;
        }
        TriMesh::EdgeFacet edge_facet;
        edge_facet.opposite_vertex = mesh.vertices[face[3 - first_idx - second_idx]];
        edge_facet.reversed        = (first_idx + 1) % 3 != second_idx;
        facets.push_back(edge_facet);
        facet_ids.push_back(facet);
    }
    return facets;
}

/**
 * @brief Checks that pair_edge_facets() read as given pairs the facets of each outward tetrahedron (four
 * consecutive logical facets) around the edge for all the orders of the facets and both directions of the edge.
 */
void check_edge_pairs_tetrahedra(const FacetList& mesh, const int first, const int second)
{
    std::vector<size_t> facet_ids;
    const std::vector<TriMesh::EdgeFacet> facets =
        facets_around_edge(mesh, first, second, facet_ids);
    std::vector<size_t> order = identity_order(facets.size());
    do {
        for (const bool swap_end_points : {false, true}) {
            std::vector<TriMesh::EdgeFacet> ordered_facets;
            for (const size_t i : order) {
                ordered_facets.push_back(facets[i]);
                ordered_facets.back().reversed = facets[i].reversed != swap_end_points;
            }
            const std::vector<int> partners =
                TriMesh::pair_edge_facets(
                    mesh.vertices[swap_end_points ? second : first],
                    mesh.vertices[swap_end_points ? first : second],
                    ordered_facets
                )
                    .given.partners;
            for (size_t i = 0; i < order.size(); ++i) {
                REQUIRE(partners[i] >= 0);
                CHECK(facet_ids[order[i]] / 4 == facet_ids[order[size_t(partners[i])]] / 4);
                CHECK(ordered_facets[i].reversed != ordered_facets[size_t(partners[i])].reversed);
            }
        }
    } while (std::next_permutation(order.begin(), order.end()));
}

/**
 * @brief Unit cubes in the cells of an n x n x n grid, with the vertices merged. All the cells: the cubes share
 * faces, most inner edges are shared by more than two faces. Checker: only the cells with an even coordinate
 * sum, the cubes touch only along edges, a mesh of closed shells (guarantee G2 of its_face_neighbors()).
 */
indexed_triangle_set cube_grid(const int n, const bool checker)
{
    const indexed_triangle_set cube = TriMesh::its_make_cube(1., 1., 1.);
    indexed_triangle_set grid;
    for (int x = 0; x < n; ++x) {
        for (int y = 0; y < n; ++y) {
            for (int z = 0; z < n; ++z) {
                if (checker && (x + y + z) % 2 != 0) {
                    continue;
                }
                indexed_triangle_set cell = cube;
                for (Vec3f& vertex : cell.vertices) {
                    vertex += Vec3f(float(x), float(y), float(z));
                }
                Domain::its_merge(grid, cell);
            }
        }
    }
    TriMesh::its_merge_vertices(grid);
    return grid;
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

TEST_CASE(
    "Reversed shells touching along an edge are separate parts for any facet order",
    "[its][face_neighbors]"
)
{
    // Both tetrahedra face inwards, so their opening and closing facets around the shared edge swap.
    const FacetList tetrahedra = tetrahedra_around_edge({0.f, 180.f});
    const FacetList mesh =
        with_far_tetrahedron(reversed_facets(tetrahedra, all_facets(tetrahedra)));
    check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 3);
}

TEST_CASE(
    "Reversed shells sharing a face with coincident facets are separate parts",
    "[its][face_neighbors]"
)
{
    const FacetList cubes = cubes_sharing_face();
    const FacetList mesh  = reversed_facets(cubes, all_facets(cubes));
    check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 12), 0, 2);
}

TEST_CASE("The parts do not depend on the facet order", "[its][face_neighbors]")
{
    SECTION("shells touching along an edge")
    {
        const FacetList mesh = tetrahedra_around_edge({0.f, 180.f});
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 2);
    }
    SECTION("three shells around an edge")
    {
        const FacetList mesh = tetrahedra_around_edge({0.f, 120.f, 240.f});
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 3);
    }
    SECTION("shells touching at a vertex")
    {
        const FacetList mesh = tetrahedra_sharing_vertex();
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 2);
    }
    SECTION("shells sharing a face")
    {
        const FacetList mesh = cubes_sharing_face();
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 12), 0, 2);
    }
    SECTION("an inverted shell touching another one along an edge")
    {
        const FacetList mesh = reversed_facets(tetrahedra_around_edge({0.f, 180.f}), {4, 5, 6, 7});
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 2);
    }
    SECTION("overlapping shells with coincident facets of different vertex fans")
    {
        // The coincident facets are copies of one facet, which are always connected.
        const FacetList mesh = tetrahedra_with_coincident_facets();
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 8), 2, 1);
    }
    SECTION("shells with coplanar facets on an oblique edge")
    {
        const FacetList mesh = tetrahedra_with_coplanar_facets();
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 2);
    }
    SECTION("thin wedges")
    {
        const FacetList mesh = thin_wedges();
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 4), 0, 2);
    }
    SECTION("a facet with an inconsistent orientation")
    {
        const indexed_triangle_set cube = TriMesh::its_make_cube(10., 10., 10.);
        const FacetList mesh = reversed_facets(FacetList{cube.vertices, cube.indices}, {5});
        check_parts_for_any_facet_order(mesh, consecutive_groups(mesh.facets.size(), 12), 6, 1);
    }
}

TEST_CASE(
    "Facets with equal angles around an edge are paired by their orientation",
    "[its][face_neighbors][pair_edge_facets]"
)
{
    SECTION("coplanar facets on an oblique edge")
    {
        check_edge_pairs_tetrahedra(tetrahedra_with_coplanar_facets(), 0, 1);
    }
    SECTION("thin wedges, whose facets differ in angle by less than the precision of a double")
    {
        check_edge_pairs_tetrahedra(thin_wedges(), 0, 1);
    }
    SECTION("tetrahedra around an edge")
    {
        check_edge_pairs_tetrahedra(tetrahedra_around_edge({0.f, 120.f, 240.f}), 0, 1);
    }
}

TEST_CASE(
    "The edge alone decides the pairing unless all the shells around it are oriented alike",
    "[its][face_neighbors][pair_edge_facets]"
)
{
    const FacetList outward = tetrahedra_around_edge({0.f, 120.f, 240.f});
    for (unsigned reversed = 0; reversed < 8; ++reversed) {
        CAPTURE(reversed);
        std::vector<size_t> reversed_facets_ids;
        for (size_t facet = 0; facet < outward.facets.size(); ++facet) {
            if ((reversed >> (facet / 4)) & 1u) {
                reversed_facets_ids.push_back(facet);
            }
        }
        const FacetList mesh = reversed_facets(outward, reversed_facets_ids);
        std::vector<size_t> facet_ids;
        const std::vector<TriMesh::EdgeFacet> facets = facets_around_edge(mesh, 0, 1, facet_ids);
        REQUIRE(facets.size() == 6);
        const TriMesh::EdgeFacetPairings pairings =
            TriMesh::pair_edge_facets(mesh.vertices[0], mesh.vertices[1], facets);
        const bool alike = reversed == 0 || reversed == 7;
        CHECK(pairings.ambiguous() == alike);
        // The reading matching the orientation of the shells pairs the facets of each shell.
        const TriMesh::EdgeFacetPairing& pairing =
            reversed == 7 ? pairings.reversed : pairings.given;
        for (size_t i = 0; i < facets.size(); ++i) {
            REQUIRE(pairing.partners[i] >= 0);
            CHECK(facet_ids[i] / 4 == facet_ids[size_t(pairing.partners[i])] / 4);
            CHECK(pairing.groups[i] == int(std::min(i, size_t(pairing.partners[i]))));
        }
    }
}

TEST_CASE(
    "Copies of a facet around an edge are paired as one",
    "[its][face_neighbors][pair_edge_facets]"
)
{
    // Two copies of the facet at 0 degrees opening a wedge closed at 90 degrees, and a reversed wedge, so the edge
    // alone decides.
    const Vec3f first{0.f, 0.f, 0.f};
    const Vec3f second{0.f, 0.f, 1.f};
    const std::vector<TriMesh::EdgeFacet> facets{
        {Vec3f{1.f, 0.f, 0.5f}, true},
        {Vec3f{0.f, 1.f, 0.5f}, false},
        {Vec3f{1.f, 0.f, 0.5f}, true},
        {Vec3f{-1.f, 0.f, 0.5f}, false},
        {Vec3f{0.f, -1.f, 0.5f}, true},
    };
    const TriMesh::EdgeFacetPairings pairings = TriMesh::pair_edge_facets(first, second, facets);
    CHECK_FALSE(pairings.ambiguous());
    const TriMesh::EdgeFacetPairing& pairing = pairings.given;
    // One copy is paired with the closing facet, the other copy is left. All three are in one group.
    CHECK(pairing.partners == std::vector<int>{1, 0, -1, 4, 3});
    CHECK(pairing.groups == std::vector<int>{0, 0, 0, 3, 3});
}

TEST_CASE(
    "Renumbering the end points of an edge whose end points coincide keeps the parts and open edges",
    "[its][face_neighbors]"
)
{
    // Distinct vertices 0 and 1 at the same position, so the edge 0-1 has zero length and no direction.
    FacetList mesh;
    mesh.vertices = {
        Vec3f{0.f, 0.f, 0.f},
        Vec3f{0.f, 0.f, 0.f},
        Vec3f{1.f, 0.f, 0.f},
        Vec3f{2.f, 0.f, 0.f},
        Vec3f{3.f, 0.f, 0.f},
        Vec3f{4.f, 0.f, 0.f},
    };
    SECTION("four faces on the edge")
    {
        mesh.facets = {{0, 1, 2}, {1, 0, 3}, {1, 0, 4}, {1, 0, 5}, {2, 1, 5}};
    }
    SECTION("copies of faces on the edge in other vertex fans")
    {
        mesh.vertices.push_back(mesh.vertices[2]);
        mesh.vertices.push_back(mesh.vertices[3]);
        mesh.facets = {{1, 0, 2}, {0, 1, 3}, {0, 1, 4}, {0, 1, 5}, {2, 0, 5}, {1, 0, 6}, {0, 1, 7}};
    }
    FacetList swapped = mesh;
    for (Index3& facet : swapped.facets) {
        for (int& vertex : facet) {
            vertex = vertex < 2 ? 1 - vertex : vertex;
        }
    }

    struct Result
    {
        Partition sequential;
        Partition parallel;
        Partition split;
        size_t parts{0};
        size_t open_edges{0};
        size_t opposite_open_edges{0};
    };

    const auto result = [](const FacetList& facets, const std::vector<size_t>& order)
    {
        const indexed_triangle_set its = ordered(facets, order);
        Result result;
        result.sequential = index_partition(
            TriMesh::its_face_neighbors(its, TriMesh::NeighborOrientation::Any),
            order
        );
        result.parallel = index_partition(
            TriMesh::its_face_neighbors_par(its, TriMesh::NeighborOrientation::Any),
            order
        );
        result.split                          = split_partition(facets, order);
        const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
        result.parts                          = size_t(stats.number_of_parts);
        result.open_edges                     = stats.open_edges;
        result.opposite_open_edges = TriMesh::its_num_open_edges(TriMesh::its_face_neighbors(its));
        return result;
    };
    const Result reference = result(mesh, identity_order(mesh.facets.size()));
    CHECK(reference.parallel == reference.sequential);
    CHECK(reference.split == reference.sequential);
    CHECK(reference.parts == reference.sequential.size());
    for (const std::vector<size_t>& order : test_orders(mesh.facets.size())) {
        CAPTURE(order);
        for (const bool swap : {false, true}) {
            CAPTURE(swap);
            const Result actual = result(swap ? swapped : mesh, order);
            CHECK(actual.sequential == reference.sequential);
            CHECK(actual.parallel == reference.parallel);
            CHECK(actual.split == reference.split);
            CHECK(actual.parts == reference.parts);
            CHECK(actual.open_edges == reference.open_edges);
            CHECK(actual.opposite_open_edges == reference.opposite_open_edges);
        }
    }
}

TEST_CASE("Face neighbors of meshes with vertices without edges", "[its][face_neighbors]")
{
    // The edges are grouped by their end point with the lower index, so the vertex with the highest index of each
    // face and the unused vertices have no edges.
    indexed_triangle_set its;
    its.vertices = {
        Vec3f{0.f, 0.f, 0.f},
        Vec3f{1.f, 0.f, 0.f},
        Vec3f{5.f, 5.f, 5.f},
        Vec3f{0.f, 1.f, 0.f},
        Vec3f{0.f, 0.f, 1.f},
        Vec3f{6.f, 6.f, 6.f},
    };
    size_t open_edges = 0;
    SECTION("a tetrahedron")
    {
        its.indices = {{0, 3, 1}, {0, 1, 4}, {0, 4, 3}, {1, 3, 4}};
    }
    SECTION("only faces with a repeated vertex, so that no face has an edge")
    {
        its.indices = {{0, 1, 0}, {3, 3, 4}, {5, 5, 5}};
        open_edges  = 9;
    }
    SECTION("no faces using the vertices with the lowest and the highest index")
    {
        its.indices = {{1, 3, 4}};
        open_edges  = 3;
    }
    for (const TriMesh::NeighborOrientation orientation :
         {TriMesh::NeighborOrientation::Opposite, TriMesh::NeighborOrientation::Any})
    {
        const std::vector<Index3> neighbors = TriMesh::its_face_neighbors(its, orientation);
        CHECK(neighbors == TriMesh::its_face_neighbors_par(its, orientation));
        CHECK(TriMesh::its_num_open_edges(neighbors) == open_edges);
        check_neighbors_consistent(
            its,
            neighbors,
            orientation == TriMesh::NeighborOrientation::Opposite
        );
    }
    CHECK(TriMesh::calculate_stats(its).open_edges == open_edges);
}

TEST_CASE(
    "The parallel face neighbor index equals the sequential one on large meshes",
    "[its][face_neighbors]"
)
{
    // In the shuffled face order, the faces around an edge are spread over the whole face range, so that a builder
    // dividing the faces among its tasks handles them in different tasks. The parallel index is also the default
    // index of its_split(), its_is_splittable() and its_number_of_patches() without a given index.
    constexpr int grid_size = 16;
    std::mt19937 rng(448);
    for (const bool checker : {false, true}) {
        CAPTURE(checker);
        indexed_triangle_set its = cube_grid(grid_size, checker);
        std::shuffle(its.indices.begin(), its.indices.end(), rng);
        for (int repetition = 0; repetition < 4; ++repetition) {
            for (const TriMesh::NeighborOrientation orientation :
                 {TriMesh::NeighborOrientation::Opposite, TriMesh::NeighborOrientation::Any})
            {
                CHECK(
                    TriMesh::its_face_neighbors_par(its, orientation)
                    == TriMesh::its_face_neighbors(its, orientation)
                );
            }
        }
        const size_t patches = TriMesh::its_number_of_patches(
            its,
            TriMesh::its_face_neighbors(its, TriMesh::NeighborOrientation::Any)
        );
        if (checker) {
            CHECK(patches == its.indices.size() / 12);
        }
        CHECK(TriMesh::its_number_of_patches(its) == patches);
        CHECK(TriMesh::its_split(its).size() == patches);
        CHECK(TriMesh::its_is_splittable(its) == (patches > 1));
    }
}
