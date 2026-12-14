#ifndef slic3r_TriangleMesh_hpp_
#define slic3r_TriangleMesh_hpp_

#include <admesh/stl.h>
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <functional>
#include <vector>
#include <Eigen/Geometry>
#include <array>
#include <utility>
#include <cassert>
#include <cinttypes>
#include <cstddef>
#include <numbers>
#include <optional>
#include <span>

#include "Slic3r/Domain/Axis.hpp"
#include "Slic3r/Domain/BoundingBox.hpp"
#include "Slic3r/Domain/Line.hpp"
#include "Slic3r/Domain/Point.hpp"
#include "Slic3r/Domain/Polygon.hpp"
#include "Slic3r/Domain/ExPolygon.hpp"
#include "Slic3r/Domain/Types.hpp"
#include "Slic3r/Utils.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

namespace Slic3r::Biz::Algorithms::TriangleMesh {

/**
 * @brief Origin of a facet of a mesh derived from a source mesh.
 */
struct SourceFacet
{
    /// Index of the source facet, -1 for a facet without a source facet (a cap of a planar cut).
    int index{-1};

    /// The facet has the vertices of the source facet in their order, so the split tree of the source facet applies to it.
    bool is_unchanged{false};
};

/**
 * @brief Indexed triangle set derived from a source mesh (its connected component, one side of its planar cut) with the origin of its facets.
 */
struct IndexedTriangleSetWithSourceFacets
{
    indexed_triangle_set its;
    std::vector<SourceFacet> source_facets;
};

/**
 * @brief Mesh derived from a source mesh (its connected component, one side of its planar cut) with the origin of its facets.
 */
struct TriangleMeshWithSourceFacets
{
    Domain::TriangleMesh mesh;
    std::vector<SourceFacet> source_facets;
};

/**
 * @brief Parts of a mesh cut by a plane.
 */
struct IndexedTriangleSetCut
{
    IndexedTriangleSetWithSourceFacets upper;
    IndexedTriangleSetWithSourceFacets lower;
};

Domain::TriangleMeshStats calculate_stats(const indexed_triangle_set& its);

Domain::TriangleMesh construct(
    const std::vector<Domain::Vec3f>& vertices,
    const std::vector<Domain::Index3>& faces
);
Domain::TriangleMesh construct(std::vector<Domain::Vec3f>&& vertices, std::vector<Domain::Index3>&& faces);
Domain::TriangleMesh construct(const indexed_triangle_set& its);
Domain::TriangleMesh construct(
    indexed_triangle_set&& its,
    const Domain::RepairedMeshErrors& errors = Domain::RepairedMeshErrors{}
);
Domain::TriangleMesh construct(std::vector<stl_facet>&& facets, bool repair = true);

Domain::Vec3d center(const Domain::TriangleMesh& mesh);

bool is_splittable(const Domain::TriangleMesh& mesh);
Domain::Polygon convex_hull(const Domain::TriangleMesh& mesh);
Domain::TriangleMesh convex_hull_3d(const Domain::TriangleMesh& mesh);

/**
@brief Compare TriangleMeshes by Bounding boxes (mainly for sort)
From Front(Z) Upper(Y) TopLeft(X) corner.
1. Seraparate group not overlaped i Z axis
2. Seraparate group not overlaped i Y axis
3. Start earlier in X (More on left side)
@param triangle_mesh1 Compare from
@param triangle_mesh2 Compare to
@return True when triangle mesh 1 is closer, upper or lefter than triangle mesh 2 other wise false
*/
bool is_front_up_left(
    const Domain::TriangleMesh& trinagle_mesh1,
    const Domain::TriangleMesh& triangle_mesh2
);
std::vector<Domain::TriangleMesh> split(const Domain::TriangleMesh& mesh);

/**
 * @brief Splits the mesh into its connected components, each with the SourceFacet of every facet, so that it is known
 *        which facet of mesh it comes from. The components with inward normals are flipped.
 */
std::vector<TriangleMeshWithSourceFacets> split_to_components(const Domain::TriangleMesh& mesh);

// Returns the bbox of the given TriangleMesh transformed by the given transformation
Domain::BoundingBox3d transformed_bounding_box(
    const Domain::TriangleMesh& mesh,
    const Domain::Transform3d& trafo
);

// Returns the bbox of the part of the given TriangleMesh, transformed by the given transformation,
// above the given z in world coordinates.
Domain::BoundingBox3d transformed_bounding_box(const Domain::TriangleMesh& mesh, const Domain::Transform3d& trafo, double world_z);

/**
 * Returns false when the output file could not be opened for writing.
 */
bool write_obj_file(const Domain::TriangleMesh& mesh, const char* output_file);

void trianglemesh_repair_on_import(stl_file& stl);

// Index of face indices incident with a vertex index.
struct VertexFaceIndex
{
public:
    using iterator = std::vector<size_t>::const_iterator;

    VertexFaceIndex(const indexed_triangle_set& its)
    {
        this->create(its);
    }

    VertexFaceIndex() {}

    void create(const indexed_triangle_set& its);

    void clear()
    {
        m_vertex_to_face_start.clear();
        m_vertex_faces_all.clear();
    }

    // Iterators of face indices incident with the input vertex_id.
    iterator begin(size_t vertex_id) const throw()
    {
        return m_vertex_faces_all.begin() + m_vertex_to_face_start[vertex_id];
    }

    iterator end(size_t vertex_id) const throw()
    {
        return m_vertex_faces_all.begin() + m_vertex_to_face_start[vertex_id + 1];
    }

    // Vertex incidence.
    size_t count(size_t vertex_id) const throw()
    {
        return m_vertex_to_face_start[vertex_id + 1] - m_vertex_to_face_start[vertex_id];
    }

    const Range<iterator> operator[](size_t vertex_id) const
    {
        return {begin(vertex_id), end(vertex_id)};
    }

    std::size_t memsize() const {
        std::size_t result{};
        result += m_vertex_to_face_start.capacity() * sizeof(std::size_t);
        result += m_vertex_faces_all.capacity() * sizeof(std::size_t);
        return result;
    }

private:
    std::vector<size_t> m_vertex_to_face_start;
    std::vector<size_t> m_vertex_faces_all;
};

// Map from a face edge to a unique edge identifier or -1 if no neighbor exists.
// Two neighbor faces share a unique edge identifier even if they are flipped.
// Used for chaining slice lines into polygons.
template <Domain::AdditionalMeshInfo mesh_info = Domain::AdditionalMeshInfo::None>
std::vector<Domain::Index3> its_face_edge_ids(
    const typename Domain::IndexedTriangleSetType<mesh_info>::type& its
);

std::vector<Domain::Index3> its_face_edge_ids(
    const indexed_triangle_set& its,
    std::function<void()> throw_on_cancel_callback
);

template <Domain::AdditionalMeshInfo mesh_info = Domain::AdditionalMeshInfo::None>
std::vector<Domain::Index3> its_face_edge_ids(
    const typename Domain::IndexedTriangleSetType<mesh_info>::type& its,
    const std::vector<char>& face_mask
);

// Having the face neighbors available, assign unique edge IDs to face edges for chaining of polygons over slices.
std::vector<Domain::Index3> its_face_edge_ids(
    const indexed_triangle_set& its,
    std::vector<Domain::Index3>& face_neighbors,
    bool assign_unbound_edges = false,
    int* num_edges            = nullptr
);

/**
 * @brief A facet sharing an edge with other facets.
 */
struct EdgeFacet
{
    /// The vertex of the facet that does not lie on the edge.
    Domain::Vec3f opposite_vertex;
    /// The facet runs along the edge from its second end point to the first one.
    bool reversed{false};
};

/**
 * @brief How the facets sharing one edge are connected, see pair_edge_facets().
 */
struct EdgeFacetPairing
{
    /// For each facet, the index of the facet paired with it, or -1. The pairing is symmetric. A partner running
    /// along the edge in the same direction (EdgeFacet::reversed equal) is a pair of inconsistently oriented facets.
    std::vector<int> partners;
    /// For each facet, the index of the first facet of its group, or -1 for a facet without a partner and without
    /// copies. A group is a pair together with the copies of its facets (facets with the same orientation and
    /// opposite vertex), all of which are connected. Without copies the groups are the pairs.
    std::vector<int> groups;

    bool operator==(const EdgeFacetPairing& other) const = default;
};

/**
 * @brief The pairings of the facets sharing one edge: with the facets read as given and read reversed.
 */
struct EdgeFacetPairings
{
    EdgeFacetPairing given;
    EdgeFacetPairing reversed;

    /// The edge alone does not decide the pairing, the orientation of the shells around it does.
    bool ambiguous() const
    {
        return !(given == reversed);
    }
};

/**
 * @brief Pairs the facets sharing one edge into neighbors, as far as the edge alone decides.
 *
 * This is the local part of the rule deciding which facets are neighbors across an edge shared by more than two
 * facets (a non-manifold edge), see its_face_neighbors() for the whole rule and what it guarantees.
 * 1. The facets are sorted by their angle around the edge directed from its lexicographically lower end point,
 *    starting from a reference direction given by the edge only, compared with exact arithmetic. At equal angles
 *    the facets closing a solid wedge (see 3.) come first, then they are ordered by their opposite vertex
 *    (lexicographically). Facets with equal orientation and opposite vertex (copies of one facet) form one unit,
 *    which is paired as a whole.
 * 2. Shells: if the units have distinct angles, their number is even and at least four, and exactly one of the two
 *    pairings of units next to each other around the edge pairs every unit with a unit of the opposite
 *    orientation, that pairing is used for both readings. The two facets of a closed, consistently oriented shell
 *    touching the other shells only along the edge are next to each other; the orientations then alternate around
 *    the edge (and both pairings qualify) only if all the shells are oriented alike, outward or reversed.
 * 3. Otherwise solid wedges: a facet bounds the solid on the side its normal does not point to, so going around
 *    the edge in the order of increasing angle, a facet running along the edge one way opens a solid wedge and a
 *    facet running the other way closes it. Each closing unit is paired with the nearest preceding unpaired
 *    opening unit (like parentheses around the cycle); the units left all have the same orientation and are
 *    paired with each other in the sorted order. This is done with the facets read as given and read reversed
 *    (opening and closing swapped, also in the order at equal angles).
 * 4. Instead of 2. and 3., an edge whose end points coincide: it has no angle, and the orientation of its facets
 *    swaps with the order of its end points. Its units are sorted by their opposite vertex; the units of a facet
 *    and of its reversed copy are paired with each other, then each unit with the nearest preceding unpaired unit
 *    of the other orientation, then the units left with each other in this order. Both readings are the same.
 * .
 * Copies of a facet are paired one by one with the copies of the paired facet, the copies left with each other.
 * The result depends neither on the order of the facets nor on the order of the end points of the edge.
 * @param first First end point of the edge.
 * @param second Second end point of the edge.
 * @param facets The facets sharing the edge.
 */
EdgeFacetPairings pair_edge_facets(
    const Domain::Vec3f& first,
    const Domain::Vec3f& second,
    std::span<const EdgeFacet> facets
);

/**
 * @brief Which facets sharing an edge are neighbors in a face neighbor index.
 */
enum class NeighborOrientation
{
    /// Only facets running along the shared edge in opposite directions (consistently oriented facets).
    Opposite,
    /// Also the facets running along the shared edge in the same direction (inconsistently oriented facets), and
    /// all the copies of a facet together with its partners. For finding connected parts independently of the
    /// facet orientation.
    Any
};

/**
 * @brief Creates the index of the neighbor faces across each edge of each face, -1 for no neighbor.
 *
 * A face with a repeated vertex index has no neighbors and is no neighbor of any face. Two faces sharing an edge
 * are neighbors. The faces around an edge shared by more than two faces are paired by pair_edge_facets(); where
 * its two readings differ (the edge is ambiguous), the orientation of the shells decides: the clusters are the sets
 * of faces connected through the edges shared by two faces, the pairs of the edges which are not ambiguous and all
 * the faces of each ambiguous edge. The ambiguous edges of a cluster whose faces have a negative total signed
 * volume (evaluated exactly) are read reversed, the others as given.
 *
 * Guarantees for the connected parts of NeighborOrientation::Any (Split, the part count):
 * - G1, for any mesh: the parts do not depend on the order of the faces or on the numbering of the vertices,
 *   neither does the number of open edges (-1 in the NeighborOrientation::Opposite index).
 * - G2: the parts are the shells of a mesh made of closed shells, where
 *   - each shell is a closed, edge-connected surface of non-degenerate faces, each of its edges is an edge of
 *     exactly two of its faces running along it in opposite directions, and its faces meet only in their shared
 *     edges and vertices;
 *   - each shell is oriented either outward or entirely reversed, chosen per shell;
 *   - the solids bounded by the shells have disjoint interiors (no shell inside another one) and two shells meet
 *     only in edges and vertices, never in a part of a face.
 *   Then each pair of neighbors also runs along its edge in opposite directions and the index has no open edges.
 * - G3, any other mesh (e.g. shells sharing a part of a face, a shell inside another one touching it, inconsistently
 *   oriented or open surfaces): the parts satisfy G1 and are otherwise unspecified. Copies of a face sharing an
 *   edge are always in the same part.
 *
 * In NeighborOrientation::Any, the faces of a group (see EdgeFacetPairing::groups) of more than two faces form a
 * cycle: each refers to the next one, so the index is not symmetric there. NeighborOrientation::Opposite is
 * symmetric.
 */
std::vector<Domain::Index3> its_face_neighbors(
    const indexed_triangle_set& its,
    NeighborOrientation orientation = NeighborOrientation::Opposite
);
std::vector<Domain::Index3> its_face_neighbors_par(
    const indexed_triangle_set& its,
    NeighborOrientation orientation = NeighborOrientation::Opposite
);

// Merge duplicate vertices, return number of vertices removed.
// This function will happily create non-manifolds if more than two faces share the same vertex position
// or more than two faces share the same edge position!
int its_merge_vertices(indexed_triangle_set& its, bool shrink_to_fit = true);

// Calculate number of degenerate faces. There should be no degenerate faces in a nice mesh.
int its_num_degenerate_faces(const indexed_triangle_set& its);
// Remove degenerate faces, return number of faces removed.
int its_remove_degenerate_faces(indexed_triangle_set& its, bool shrink_to_fit = true);

// Remove vertices, which none of the faces references. Return number of freed vertices.
int its_compactify_vertices(indexed_triangle_set& its, bool shrink_to_fit = true);

// store part of index triangle set
bool its_store_triangle_to_obj(
    const indexed_triangle_set& its,
    const char* obj_filename,
    size_t triangle_index
);
bool its_store_triangles_to_obj(
    const indexed_triangle_set& its,
    const char* obj_filename,
    const std::vector<size_t>& triangles
);

std::vector<indexed_triangle_set> its_split(const indexed_triangle_set& its);
std::vector<indexed_triangle_set> its_split(
    const indexed_triangle_set& its,
    std::vector<Domain::Index3>& face_neighbors
);

// Number of disconnected patches. Faces are connected if they are neighbors in
// its_face_neighbors(its, NeighborOrientation::Any), which is also what its_split() and its_is_splittable() use.
size_t its_number_of_patches(const indexed_triangle_set& its);
size_t its_number_of_patches(
    const indexed_triangle_set& its,
    const std::vector<Domain::Index3>& face_neighbors
);
// Same as its_number_of_patches(its) > 1, but faster.
bool its_is_splittable(const indexed_triangle_set& its);
bool its_is_splittable(const indexed_triangle_set& its, const std::vector<Domain::Index3>& face_neighbors);

// Calculate number of unconnected face edges. There should be no unconnected edge in a manifold mesh.
size_t its_num_open_edges(const indexed_triangle_set& its);
size_t its_num_open_edges(const std::vector<Domain::Index3>& face_neighbors);

// Calculate and returns the list of unconnected face edges.
// Each edge is represented by the indices of the two endpoint vertices
std::vector<std::pair<int, int>> its_get_open_edges(const indexed_triangle_set& its);

// Shrink the vectors of its.vertices and its.faces to a minimum size by reallocating the two vectors.
void its_shrink_to_fit(indexed_triangle_set& its);

// For convex hull calculation: Transform mesh, trim it by the Z plane and collect all vertices. Duplicate vertices will be produced.
void its_collect_mesh_projection_points_above(
    const indexed_triangle_set& its,
    const Domain::SquareMatrix3f& m,
    const float z,
    Domain::Points& all_pts
);
void its_collect_mesh_projection_points_above(
    const indexed_triangle_set& its,
    const Domain::Transform3f& t,
    const float z,
    Domain::Points& all_pts
);

// 2D convex hull of a transformed mesh above z: the hull of the points of the function above (the
// vertices at or above z and the crossings of the edges with z), as Geometry::convex_hull() gives it
// whatever the split of the triangles: an empty polygon for fewer than 3 distinct points, and the
// segment of the two extreme points for 3 or more collinear ones.
Domain::Polygon its_convex_hull_2d_above(
    const indexed_triangle_set& its,
    const Domain::SquareMatrix3f& m,
    const float z
);
Domain::Polygon its_convex_hull_2d_above(
    const indexed_triangle_set& its,
    const Domain::Transform3f& t,
    const float z
);

// For tests only: as above, with the triangles split into ranges of at most grain_size triangles,
// whose hulls are computed in parallel and then merged. A grain_size of 0 selects the split of the
// function above.
Domain::Polygon its_convex_hull_2d_above_in_ranges(
    const indexed_triangle_set& its,
    const Domain::Transform3f& t,
    const float z,
    const size_t grain_size
);

// Index of a vertex inside triangle_indices.
inline int its_triangle_vertex_index(const stl_triangle_vertex_indices& triangle_indices, int vertex_idx)
{
    return vertex_idx == triangle_indices[0] ? 0 :
        vertex_idx == triangle_indices[1]    ? 1 :
        vertex_idx == triangle_indices[2]    ? 2 :
                                               -1;
}

inline Domain::Index2 its_triangle_edge(const stl_triangle_vertex_indices& triangle_indices, int edge_idx)
{
    int next_edge_idx = (edge_idx == 2) ? 0 : edge_idx + 1;
    return {triangle_indices[edge_idx], triangle_indices[next_edge_idx]};
}

// Index of an edge inside triangle.
inline int its_triangle_edge_index(
    const stl_triangle_vertex_indices& triangle_indices,
    const std::array<int, 2>& triangle_edge
)
{
    return triangle_edge[0] == triangle_indices[0] && triangle_edge[1] == triangle_indices[1] ? 0 :
        triangle_edge[0] == triangle_indices[1] && triangle_edge[1] == triangle_indices[2]    ? 1 :
        triangle_edge[0] == triangle_indices[2] && triangle_edge[1] == triangle_indices[0]    ? 2 :
                                                                                                -1;
}

inline stl_normal its_unnormalized_normal(const indexed_triangle_set& its, size_t face_id)
{
    Domain::its_triangle tri = Domain::its_triangle_vertices(its, face_id);
    return (tri[1] - tri[0]).cross(tri[2] - tri[0]);
}

float its_average_edge_length(const indexed_triangle_set& its);

std::vector<Domain::Vec3f> its_face_normals(const indexed_triangle_set& its);

inline Domain::Vec3f face_normal(const stl_vertex vertex[3])
{
    return (vertex[1] - vertex[0]).cross(vertex[2] - vertex[1]).normalized();
}

inline Domain::Vec3f face_normal_normalized(const stl_vertex vertex[3])
{
    return face_normal(vertex).normalized();
}

inline Domain::Vec3f its_face_normal(const indexed_triangle_set& its, const stl_triangle_vertex_indices face)
{
    const stl_vertex vertices[3]{its.vertices[face[0]], its.vertices[face[1]], its.vertices[face[2]]};
    return face_normal_normalized(vertices);
}

inline Domain::Vec3f its_face_normal(const indexed_triangle_set& its, const int face_idx)
{
    return its_face_normal(its, its.indices[face_idx]);
}

indexed_triangle_set its_make_tetrahedron(float size = 1.f);
indexed_triangle_set its_make_cube(double x, double y, double z);
indexed_triangle_set its_make_prism(float width, float length, float height);
indexed_triangle_set its_make_cylinder(double r, double h, double fa = (2 * std::numbers::pi / 360));
indexed_triangle_set its_make_cone(double r, double h, double fa = (2 * std::numbers::pi / 360));
indexed_triangle_set its_make_frustum(double r, double h, double fa = (2 * std::numbers::pi / 360));
indexed_triangle_set its_make_frustum_dowel(double r, double h, int sectorCount);
indexed_triangle_set its_make_pyramid(float base, float height);
indexed_triangle_set its_make_sphere(double radius, double fa);
indexed_triangle_set its_make_snap(
    double r,
    double h,
    float space_proportion = 0.25f,
    float bulge_proportion = 0.125f
);
indexed_triangle_set its_make_torus(
    double r,
    double t,
    double ra = (2 * std::numbers::pi / 360),
    double ta = (2 * std::numbers::pi / 360)
);

indexed_triangle_set its_convex_hull(const std::vector<Domain::Vec3f>& pts);

inline indexed_triangle_set its_convex_hull(const indexed_triangle_set& its)
{
    return its_convex_hull(its.vertices);
}

inline Domain::TriangleMesh make_cube(double x, double y, double z)
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_cube(x, y, z));
}

inline Domain::TriangleMesh make_prism(float width, float length, float height)
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_prism(width, length, height));
}

inline Domain::TriangleMesh make_cylinder(double r, double h, double fa = (2 * std::numbers::pi / 360))
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_cylinder(r, h, fa));
}

inline Domain::TriangleMesh make_cone(double r, double h, double fa = (2 * std::numbers::pi / 360))
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_cone(r, h, fa));
}

inline Domain::TriangleMesh make_pyramid(float base, float height)
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_pyramid(base, height));
}

inline Domain::TriangleMesh make_sphere(double rho, double fa = (2 * std::numbers::pi / 360))
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_sphere(rho, fa));
}

inline Domain::TriangleMesh make_torus(
    double r,
    double t,
    double ra = (2 * std::numbers::pi / 360),
    double ta = (2 * std::numbers::pi / 360)
)
{
    using Biz::Algorithms::TriangleMesh::construct;
    return construct(its_make_torus(r, t, ra, ta));
}

} // namespace Slic3r::Biz::Algorithms::TriangleMesh

#endif
