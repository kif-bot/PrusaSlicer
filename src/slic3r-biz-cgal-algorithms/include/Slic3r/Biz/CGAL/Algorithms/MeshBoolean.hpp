#ifndef libslic3r_MeshBoolean_hpp_
#define libslic3r_MeshBoolean_hpp_

#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include <memory>
#include <exception>
#include <Eigen/Geometry>
#include <utility>
#include <vector>

#include "admesh/stl.h"

namespace Slic3r::Biz::CGAL::Algorithms::MeshBoolean {

using EigenMesh = std::pair<Eigen::MatrixXd, Eigen::MatrixXi>;

Domain::TriangleMesh eigen_to_triangle_mesh(const EigenMesh &emesh);
EigenMesh triangle_mesh_to_eigen(const Domain::TriangleMesh &mesh);

void minus(EigenMesh &A, const EigenMesh &B);
void self_union(EigenMesh &A);
    
void minus(Domain::TriangleMesh& A, const Domain::TriangleMesh& B);
void self_union(Domain::TriangleMesh& mesh);

namespace cgal {

struct CGALMesh;

struct CGALMeshDeleter { void operator()(CGALMesh *ptr); };
using CGALMeshPtr = std::unique_ptr<CGALMesh, CGALMeshDeleter>;

CGALMeshPtr clone(const CGALMesh &m);

CGALMeshPtr triangle_mesh_to_cgal(
    const std::vector<stl_vertex> &V,
    const std::vector<stl_triangle_vertex_indices> &F);

inline CGALMeshPtr triangle_mesh_to_cgal(const indexed_triangle_set &M)
{
    return triangle_mesh_to_cgal(M.vertices, M.indices);
}
inline CGALMeshPtr triangle_mesh_to_cgal(const Domain::TriangleMesh &M)
{
    return triangle_mesh_to_cgal(M.its);
}

Domain::TriangleMesh cgal_to_triangle_mesh(const CGALMesh &cgalmesh);
indexed_triangle_set cgal_to_indexed_triangle_set(const CGALMesh &cgalmesh);

// Do boolean mesh difference with CGAL bypassing igl.
void minus(Domain::TriangleMesh &A, const Domain::TriangleMesh &B);
void plus(Domain::TriangleMesh &A, const Domain::TriangleMesh &B);
void intersect(Domain::TriangleMesh &A, const Domain::TriangleMesh &B);

void minus(indexed_triangle_set &A, const indexed_triangle_set &B);
void plus(indexed_triangle_set &A, const indexed_triangle_set &B);
void intersect(indexed_triangle_set &A, const indexed_triangle_set &B);

void minus(CGALMesh &A, CGALMesh &B);
void plus(CGALMesh &A, CGALMesh &B);
void intersect(CGALMesh &A, CGALMesh &B);

bool does_self_intersect(const Domain::TriangleMesh &mesh);
bool does_self_intersect(const CGALMesh &mesh);

bool does_bound_a_volume(const CGALMesh &mesh);

/// Thresholds of repair_rounding_folds(): edges shorter than the threshold are collapsed, triangles lower than it
/// flipped. They are lengths in the coordinates of the repaired mesh (for a part of the merge its object coordinates,
/// for an export the coordinates of the file).
/// Rounding a boolean result to float (mostly when an export moves it to bed coordinates) folds
/// slivers over their neighbours. Measured in fork issue #251 (evidence/251):
/// - 0.001 mm leaves some folds (6 -> 5 self-intersecting pairs of an export about 100 mm from the origin).
/// - 0.01 mm repairs every fold of exports up to about 400 mm from the origin, changing the volume
/// by less than 0.001 %.
/// - Further from the origin the float steps are coarser: an export about 520 mm from the origin
/// (later export rounds drift there, fork issue #982) keeps one fold at 0.01 mm, and 0.02 mm
/// repairs it with a volume change of 0.0004 mm3.
constexpr double ROUNDING_FOLD_THRESHOLD = 0.01;
/// Used only when the repair with ROUNDING_FOLD_THRESHOLD removed some self-intersecting pairs and left at most
/// ROUNDING_FOLD_RETRY_MAX_PAIRS.
constexpr double ROUNDING_FOLD_RETRY_THRESHOLD = 0.02;
/// A mesh with more self-intersecting face pairs is not repaired, it intersects itself for real. Rounding folded at
/// most 109 pairs of a measured mesh (a sphere of 330k faces with a hole), a measured real self-intersection of a
/// large mesh had 1310 pairs (evidence/251/r2).
constexpr size_t ROUNDING_FOLD_MAX_PAIRS = 200;
/// The 0.01 mm repair left 3 and 7 pairs where 0.02 mm then succeeded (evidence/251/r2). A real
/// self-intersection keeps its pairs (14 of 14 in a measured mesh).
constexpr size_t ROUNDING_FOLD_RETRY_MAX_PAIRS = 10;

/// Repair the slivers folded over by float rounding that make a mesh self-intersect: the faces of the
/// self-intersecting pairs and the faces sharing a vertex with them are repaired, first with
/// ROUNDING_FOLD_THRESHOLD, then, when only a few folds are left, once more with ROUNDING_FOLD_RETRY_THRESHOLD.
/// A repaired mesh replaces @p its only if it is closed, free of self-intersections, bounds a volume and keeps
/// the volume of @p its within 1e-4 relative, after the conversion to float. For a part of a few mm far from the
/// origin, the float rounding alone may exceed that tolerance; it is then kept as it was.
/// Never throws.
/// @param repaired_mesh When not null, receives the repaired mesh, checked as above.
/// @return Whether @p its was replaced.
bool repair_rounding_folds(indexed_triangle_set& its, CGALMeshPtr* repaired_mesh = nullptr);

/// One repair as repair_rounding_folds() does it, with the given threshold and no retry. For measurements.
bool repair_rounding_folds(
    indexed_triangle_set& its,
    double threshold,
    CGALMeshPtr* repaired_mesh = nullptr
);

bool empty(const CGALMesh &mesh);

} // namespace cgal

} // namespace Slic3r::MeshBoolean

#endif // libslic3r_MeshBoolean_hpp_
