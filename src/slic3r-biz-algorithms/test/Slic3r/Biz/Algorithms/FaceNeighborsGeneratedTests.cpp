#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Geometry>

using namespace Slic3r;
using Domain::Index3;
using Domain::Vec3f;

namespace TriMesh = Biz::Algorithms::TriangleMesh;

// Generated arrangements of closed shells touching each other along edges and at vertices, checked against the
// known shell of each face (guarantee G2 of its_face_neighbors()), and generated meshes outside of G2 checked for
// independence of the face order and the vertex numbering (guarantee G1).

namespace {

using GridPoint = Eigen::Matrix<int, 3, 1>;

/**
 * @brief A mesh with the shell of each face.
 */
struct ShellMesh
{
    std::vector<Vec3f> vertices;
    std::vector<Index3> faces;
    std::vector<int> shells;
    int shell_count{0};
};

using Partition = std::set<std::set<size_t>>;

Partition expected_partition(const ShellMesh& mesh)
{
    std::map<int, std::set<size_t>> shells;
    for (size_t face = 0; face < mesh.faces.size(); ++face) {
        shells[mesh.shells[face]].insert(face);
    }
    Partition partition;
    for (const auto& [shell, faces] : shells) {
        partition.insert(faces);
    }
    return partition;
}

/**
 * @brief The connected components of a face neighbor index or of the admesh neighbors.
 */
template <class Neighbors>
Partition neighbor_partition(const size_t face_count, const Neighbors& neighbors)
{
    std::vector<std::vector<size_t>> links(face_count);
    for (size_t face = 0; face < face_count; ++face) {
        for (int edge = 0; edge < 3; ++edge) {
            const int other = neighbors(face, edge);
            if (other >= 0) {
                links[face].push_back(size_t(other));
                links[size_t(other)].push_back(face);
            }
        }
    }
    Partition partition;
    std::vector<bool> visited(face_count, false);
    for (size_t seed = 0; seed < face_count; ++seed) {
        if (visited[seed]) {
            continue;
        }
        std::set<size_t> component;
        std::vector<size_t> stack{seed};
        visited[seed] = true;
        while (!stack.empty()) {
            const size_t face = stack.back();
            stack.pop_back();
            component.insert(face);
            for (const size_t other : links[face]) {
                if (!visited[other]) {
                    visited[other] = true;
                    stack.push_back(other);
                }
            }
        }
        partition.insert(component);
    }
    return partition;
}

Partition index_partition(const std::vector<Index3>& neighbors)
{
    return neighbor_partition(
        neighbors.size(),
        [&neighbors](const size_t face, const int edge) { return neighbors[face][edge]; }
    );
}

indexed_triangle_set to_its(const ShellMesh& mesh)
{
    indexed_triangle_set its;
    its.vertices = mesh.vertices;
    its.indices  = mesh.faces;
    return its;
}

std::vector<stl_facet> to_stl_facets(const indexed_triangle_set& its)
{
    std::vector<stl_facet> facets;
    for (const Index3& face : its.indices) {
        stl_facet facet{};
        for (int i = 0; i < 3; ++i) {
            facet.vertex[i] = its.vertices[size_t(face[i])];
        }
        facet.normal =
            (facet.vertex[1] - facet.vertex[0])
                .cross(facet.vertex[2] - facet.vertex[0])
                .normalized();
        facets.push_back(facet);
    }
    return facets;
}

stl_file make_stl(const indexed_triangle_set& its)
{
    stl_file stl;
    stl.stats.type                = inmemory;
    stl.stats.number_of_facets    = uint32_t(its.indices.size());
    stl.stats.original_num_facets = int(its.indices.size());
    stl_allocate(&stl);
    stl.facet_start = to_stl_facets(its);
    return stl;
}

/// A face given by the coordinates of its vertices.
using FaceGeometry = std::array<float, 9>;
/// The faces of each part of a mesh, given by their geometry only.
using GeometricPartition = std::multiset<std::multiset<FaceGeometry>>;

/**
 * @brief The geometry of a face, independent of which of its vertices is stored first. If oriented, the
 * orientation is kept, otherwise the vertices are sorted.
 */
FaceGeometry face_geometry(const std::array<Vec3f, 3>& vertices, const bool oriented)
{
    std::array<std::array<float, 3>, 3> points{};
    for (int i = 0; i < 3; ++i) {
        points[i] = {vertices[i].x(), vertices[i].y(), vertices[i].z()};
    }
    if (oriented) {
        // The lowest of the rotations, also for a face with a repeated vertex.
        std::array<std::array<float, 3>, 3> lowest = points;
        for (int rotation = 1; rotation < 3; ++rotation) {
            std::rotate(points.begin(), points.begin() + 1, points.end());
            lowest = std::min(lowest, points);
        }
        points = lowest;
    } else {
        std::sort(points.begin(), points.end());
    }
    FaceGeometry geometry{};
    for (int i = 0; i < 9; ++i) {
        geometry[i] = points[i / 3][i % 3];
    }
    return geometry;
}

GeometricPartition geometric_partition(
    const indexed_triangle_set& its,
    const Partition& partition,
    const bool oriented
)
{
    GeometricPartition result;
    for (const std::set<size_t>& component : partition) {
        std::multiset<FaceGeometry> faces;
        for (const size_t face : component) {
            const Index3& indices = its.indices[face];
            faces.insert(face_geometry(
                {its.vertices[size_t(indices[0])],
                 its.vertices[size_t(indices[1])],
                 its.vertices[size_t(indices[2])]},
                oriented
            ));
        }
        result.insert(faces);
    }
    return result;
}

/**
 * @brief The parts found by Split as sets of face indices of the split mesh.
 */
Partition split_partition(const indexed_triangle_set& its)
{
    Partition partition;
    for (const TriMesh::TriangleMeshWithSourceFacets& component :
         TriMesh::split_to_components(TriMesh::construct(its)))
    {
        std::set<size_t> faces;
        for (const TriMesh::SourceFacet& source : component.source_facets) {
            faces.insert(source.index);
        }
        partition.insert(faces);
    }
    return partition;
}

/**
 * @brief The Kuhn triangulation of a grid of n x n x n unit cubes: each cube is split into six tetrahedra around
 * its main diagonal. Tetrahedra of the triangulation meet in common faces, edges or vertices only.
 */
struct KuhnGrid
{
    int n{0};
    std::vector<GridPoint> points;
    /// The vertices of each tetrahedron.
    std::vector<std::array<int, 4>> tetrahedra;
    /// The tetrahedra sharing a face with each tetrahedron, -1 at the boundary of the grid.
    std::vector<std::array<int, 4>> face_neighbors;

    explicit KuhnGrid(const int size) : n(size)
    {
        for (int x = 0; x <= n; ++x) {
            for (int y = 0; y <= n; ++y) {
                for (int z = 0; z <= n; ++z) {
                    points.emplace_back(x, y, z);
                }
            }
        }
        const auto index = [this](const GridPoint& p)
        { return (p.x() * (n + 1) + p.y()) * (n + 1) + p.z(); };
        std::array<int, 3> axes{0, 1, 2};
        for (int x = 0; x < n; ++x) {
            for (int y = 0; y < n; ++y) {
                for (int z = 0; z < n; ++z) {
                    std::sort(axes.begin(), axes.end());
                    do {
                        GridPoint p(x, y, z);
                        std::array<int, 4> tetrahedron{index(p), 0, 0, 0};
                        for (int i = 0; i < 3; ++i) {
                            p[axes[i]] += 1;
                            tetrahedron[i + 1] = index(p);
                        }
                        tetrahedra.push_back(tetrahedron);
                    } while (std::next_permutation(axes.begin(), axes.end()));
                }
            }
        }
        std::map<std::array<int, 3>, std::vector<std::pair<int, int>>> faces;
        for (int t = 0; t < int(tetrahedra.size()); ++t) {
            for (int omitted = 0; omitted < 4; ++omitted) {
                faces[face_key(t, omitted)].emplace_back(t, omitted);
            }
        }
        face_neighbors.assign(tetrahedra.size(), {-1, -1, -1, -1});
        for (const auto& [key, owners] : faces) {
            if (owners.size() == 2) {
                face_neighbors[owners[0].first][owners[0].second] = owners[1].first;
                face_neighbors[owners[1].first][owners[1].second] = owners[0].first;
            }
        }
    }

    /// The sorted vertices of the face of the tetrahedron without the vertex omitted.
    std::array<int, 3> face_key(const int tetrahedron, const int omitted) const
    {
        std::array<int, 3> key{};
        int count = 0;
        for (int i = 0; i < 4; ++i) {
            if (i != omitted) {
                key[count++] = tetrahedra[tetrahedron][i];
            }
        }
        std::sort(key.begin(), key.end());
        return key;
    }

    /// The face of the tetrahedron without the vertex omitted, oriented outward.
    Index3 outward_face(const int tetrahedron, const int omitted) const
    {
        const std::array<int, 3> key = face_key(tetrahedron, omitted);
        const GridPoint& a           = points[key[0]];
        const GridPoint normal       = (points[key[1]] - a).cross(points[key[2]] - a);
        const int inside             = normal.dot(points[tetrahedra[tetrahedron][omitted]] - a);
        return inside < 0 ? Index3{key[0], key[1], key[2]} : Index3{key[0], key[2], key[1]};
    }
};

/**
 * @brief Parameters of a generated arrangement.
 */
struct Arrangement
{
    /// Shells may share faces (outside of G2).
    bool share_faces{false};
    /// Probability of reversing a shell.
    double reverse{0.5};
    /// Probability of giving a shell its own copy of one of its vertices.
    double split_vertex{0.};
    /// Move the grid points randomly by up to this amount.
    float jitter{0.f};
    /// Rotate, scale and move the grid.
    bool transform{false};
};

/**
 * @brief Generates closed shells: face connected clusters of the tetrahedra of a Kuhn grid. Without shared faces,
 * no two clusters share a face, so the shells meet only in edges and vertices. A cluster is kept only if its
 * boundary is a closed, edge-connected surface in which each edge belongs to exactly two faces.
 */
ShellMesh generate_shells(std::mt19937& rng, const Arrangement& arrangement)
{
    const KuhnGrid grid(std::uniform_int_distribution<int>(2, 3)(rng));
    const int tetrahedron_count = int(grid.tetrahedra.size());
    std::vector<int> cluster_of(grid.tetrahedra.size(), -1);
    const int attempts = std::uniform_int_distribution<int>(3, 16)(rng);
    std::uniform_int_distribution<int> random_tetrahedron(0, tetrahedron_count - 1);

    const auto can_join = [&](const int tetrahedron, const int cluster)
    {
        if (cluster_of[tetrahedron] != -1) {
            return false;
        }
        if (arrangement.share_faces) {
            return true;
        }
        for (const int neighbor : grid.face_neighbors[tetrahedron]) {
            if (neighbor >= 0 && cluster_of[neighbor] != -1 && cluster_of[neighbor] != cluster) {
                return false;
            }
        }
        return true;
    };

    int cluster_count = 0;
    for (int attempt = 0; attempt < attempts; ++attempt) {
        const int cluster = cluster_count;
        int seed          = -1;
        for (int i = 0; i < 20 && seed == -1; ++i) {
            const int candidate = random_tetrahedron(rng);
            if (can_join(candidate, cluster)) {
                seed = candidate;
            }
        }
        if (seed == -1) {
            continue;
        }
        std::vector<int> members{seed};
        cluster_of[seed] = cluster;
        const int size   = std::uniform_int_distribution<int>(1, 6)(rng);
        while (int(members.size()) < size) {
            std::vector<int> candidates;
            for (const int member : members) {
                for (const int neighbor : grid.face_neighbors[member]) {
                    if (neighbor >= 0 && can_join(neighbor, cluster)) {
                        candidates.push_back(neighbor);
                    }
                }
            }
            if (candidates.empty()) {
                break;
            }
            const int chosen =
                candidates[std::uniform_int_distribution<size_t>(0, candidates.size() - 1)(rng)];
            cluster_of[chosen] = cluster;
            members.push_back(chosen);
        }

        // The boundary of the cluster: each edge in exactly two faces, the faces connected through the edges.
        std::vector<Index3> boundary;
        for (const int member : members) {
            for (int omitted = 0; omitted < 4; ++omitted) {
                const int neighbor = grid.face_neighbors[member][omitted];
                if (neighbor < 0 || cluster_of[neighbor] != cluster) {
                    boundary.push_back(grid.outward_face(member, omitted));
                }
            }
        }
        std::map<std::pair<int, int>, std::vector<size_t>> edges;
        for (size_t face = 0; face < boundary.size(); ++face) {
            for (int i = 0; i < 3; ++i) {
                const int a = boundary[face][i];
                const int b = boundary[face][(i + 1) % 3];
                edges[{std::min(a, b), std::max(a, b)}].push_back(face);
            }
        }
        bool valid = true;
        std::vector<size_t> parent(boundary.size());
        std::iota(parent.begin(), parent.end(), size_t{0});
        const auto find = [&parent](size_t face)
        {
            while (parent[face] != face) {
                face = parent[face] = parent[parent[face]];
            }
            return face;
        };
        for (const auto& [edge, faces] : edges) {
            if (faces.size() != 2) {
                valid = false;
                break;
            }
            parent[find(faces[0])] = find(faces[1]);
        }
        for (size_t face = 0; valid && face < boundary.size(); ++face) {
            valid = find(face) == find(0);
        }
        if (valid) {
            ++cluster_count;
        } else {
            for (const int member : members) {
                cluster_of[member] = -1;
            }
        }
    }

    // The positions of the grid points.
    std::vector<Eigen::Vector3d> positions;
    std::uniform_real_distribution<double> unit(-1., 1.);
    Eigen::Matrix3d rotation = Eigen::Matrix3d::Identity();
    Eigen::Vector3d offset   = Eigen::Vector3d::Zero();
    double scale             = 1.;
    if (arrangement.transform) {
        rotation =
            Eigen::Quaterniond(unit(rng), unit(rng), unit(rng), unit(rng))
                .normalized()
                .toRotationMatrix();
        scale  = std::uniform_real_distribution<double>(0.5, 40.)(rng);
        offset = Eigen::Vector3d(unit(rng), unit(rng), unit(rng)) * 200.;
    }
    for (const GridPoint& point : grid.points) {
        Eigen::Vector3d position = point.cast<double>();
        if (arrangement.jitter > 0.f) {
            position +=
                Eigen::Vector3d(unit(rng), unit(rng), unit(rng)) * double(arrangement.jitter);
        }
        positions.push_back(rotation * position * scale + offset);
    }

    ShellMesh mesh;
    mesh.shell_count = cluster_count;
    for (const Eigen::Vector3d& position : positions) {
        mesh.vertices.push_back(position.cast<float>());
    }
    std::bernoulli_distribution reverse(arrangement.reverse);
    std::bernoulli_distribution split_vertex(arrangement.split_vertex);
    for (int cluster = 0; cluster < cluster_count; ++cluster) {
        const bool reversed = reverse(rng);
        std::map<int, int> own_vertex;
        for (int t = 0; t < tetrahedron_count; ++t) {
            if (cluster_of[t] != cluster) {
                continue;
            }
            for (int omitted = 0; omitted < 4; ++omitted) {
                const int neighbor = grid.face_neighbors[t][omitted];
                if (neighbor >= 0 && cluster_of[neighbor] == cluster) {
                    continue;
                }
                Index3 face = grid.outward_face(t, omitted);
                if (reversed) {
                    std::swap(face[1], face[2]);
                }
                for (int& vertex : face) {
                    auto it = own_vertex.find(vertex);
                    if (it == own_vertex.end()) {
                        int image = vertex;
                        if (split_vertex(rng)) {
                            image = int(mesh.vertices.size());
                            mesh.vertices.push_back(mesh.vertices[size_t(vertex)]);
                        }
                        it = own_vertex.emplace(vertex, image).first;
                    }
                    vertex = it->second;
                }
                mesh.faces.push_back(face);
                mesh.shells.push_back(cluster);
            }
        }
    }
    return mesh;
}

/**
 * @brief The same mesh with the faces in a random order and the vertices randomly renumbered.
 */
ShellMesh shuffled(const ShellMesh& mesh, std::mt19937& rng)
{
    std::vector<int> vertex_order(mesh.vertices.size());
    std::iota(vertex_order.begin(), vertex_order.end(), 0);
    std::shuffle(vertex_order.begin(), vertex_order.end(), rng);
    std::vector<size_t> face_order(mesh.faces.size());
    std::iota(face_order.begin(), face_order.end(), size_t{0});
    std::shuffle(face_order.begin(), face_order.end(), rng);

    ShellMesh result;
    result.shell_count = mesh.shell_count;
    result.vertices.resize(mesh.vertices.size());
    for (size_t vertex = 0; vertex < mesh.vertices.size(); ++vertex) {
        result.vertices[size_t(vertex_order[vertex])] = mesh.vertices[vertex];
    }
    std::uniform_int_distribution<int> rotation(0, 2);
    for (const size_t face : face_order) {
        Index3 indices;
        const int first = rotation(rng);
        for (int i = 0; i < 3; ++i) {
            indices[i] = vertex_order[size_t(mesh.faces[face][(first + i) % 3])];
        }
        result.faces.push_back(indices);
        result.shells.push_back(mesh.shells[face]);
    }
    return result;
}

/**
 * @brief What the generated arrangements contain.
 */
struct Coverage
{
    size_t meshes{0};
    size_t faces{0};
    /// Meshes with an edge shared by three or more shells.
    size_t three_shells_on_edge{0};
    /// Meshes with an edge shared by two or more shells all reversed.
    size_t reversed_on_edge{0};
    /// Meshes with an edge shared by shells of both orientations.
    size_t mixed_on_edge{0};
    /// Meshes with a face whose three edges are all shared with other shells.
    size_t enclosed_face{0};
};

void
add_coverage(const ShellMesh& mesh, const std::vector<bool>& reversed_shells, Coverage& coverage)
{
    std::map<std::pair<int, int>, std::set<int>> edge_shells;
    for (size_t face = 0; face < mesh.faces.size(); ++face) {
        for (int i = 0; i < 3; ++i) {
            const int a = mesh.faces[face][i];
            const int b = mesh.faces[face][(i + 1) % 3];
            edge_shells[{std::min(a, b), std::max(a, b)}].insert(mesh.shells[face]);
        }
    }
    bool three    = false;
    bool reversed = false;
    bool mixed    = false;
    for (const auto& [edge, shells] : edge_shells) {
        three = three || shells.size() >= 3;
        if (shells.size() >= 2) {
            size_t reversed_count = 0;
            for (const int shell : shells) {
                reversed_count += reversed_shells[size_t(shell)];
            }
            reversed = reversed || reversed_count == shells.size();
            mixed    = mixed || (reversed_count > 0 && reversed_count < shells.size());
        }
    }
    bool enclosed = false;
    for (const Index3& face : mesh.faces) {
        bool all_shared = true;
        for (int i = 0; i < 3; ++i) {
            const int a = face[i];
            const int b = face[(i + 1) % 3];
            all_shared  = all_shared && edge_shells[{std::min(a, b), std::max(a, b)}].size() > 1;
        }
        enclosed = enclosed || all_shared;
    }
    ++coverage.meshes;
    coverage.faces += mesh.faces.size();
    coverage.three_shells_on_edge += three;
    coverage.reversed_on_edge += reversed;
    coverage.mixed_on_edge += mixed;
    coverage.enclosed_face += enclosed;
}

/**
 * @brief Failures of the checks of the shells, with the first failing case of each.
 */
struct Failures
{
    std::map<std::string, size_t> counts;
    std::map<std::string, std::string> first;

    void check(const bool ok, const std::string& name, const std::string& context)
    {
        size_t& count = counts[name];
        if (!ok) {
            if (count == 0) {
                first[name] = context;
            }
            ++count;
        }
    }

    size_t total() const
    {
        size_t sum = 0;
        for (const auto& [name, count] : counts) {
            sum += count;
        }
        return sum;
    }

    std::string report() const
    {
        std::ostringstream out;
        for (const auto& [name, count] : counts) {
            out << name << ": " << count << " failed";
            if (count > 0) {
                out << " (first: " << first.at(name) << ")";
            }
            out << "\n";
        }
        return out.str();
    }
};

/**
 * @brief Checks that the parts of the mesh are its shells, in both index builders, the statistics, Split and the
 * repair on import.
 */
void check_shells(const ShellMesh& mesh, Failures& failures, const std::string& context)
{
    const indexed_triangle_set its = to_its(mesh);
    const Partition expected       = expected_partition(mesh);
    const size_t shell_count       = expected.size();

    const std::vector<Index3> any =
        TriMesh::its_face_neighbors(its, TriMesh::NeighborOrientation::Any);
    const std::vector<Index3> any_par =
        TriMesh::its_face_neighbors_par(its, TriMesh::NeighborOrientation::Any);
    failures.check(index_partition(any) == expected, "index (sequential)", context);
    failures.check(index_partition(any_par) == expected, "index (parallel)", context);
    failures.check(any == any_par, "both builders equal", context);

    const std::vector<Index3> opposite = TriMesh::its_face_neighbors(its);
    bool closed                        = true;
    for (const Index3& neighbors : opposite) {
        for (const int neighbor : neighbors) {
            closed = closed && neighbor >= 0;
        }
    }
    failures.check(
        closed && index_partition(opposite) == expected,
        "orientation consistent index",
        context
    );

    const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
    failures.check(
        size_t(stats.number_of_parts) == shell_count && stats.open_edges == 0,
        "statistics",
        context
    );
    failures.check(split_partition(its) == expected, "Split", context);

    // The repair on import keeps the faces (all of them are connected) and their order.
    stl_file stl = make_stl(its);
    TriMesh::trianglemesh_repair_on_import(stl);
    const bool kept = stl.stats.number_of_facets == its.indices.size();
    failures.check(
        kept
            && neighbor_partition(
                   its.indices.size(),
                   [&stl](const size_t face, const int edge)
                   { return stl.neighbors_start[face].neighbor[edge]; }
               ) == expected,
        "repair: admesh neighbors",
        context
    );
    indexed_triangle_set repaired;
    stl_generate_shared_vertices(&stl, repaired);
    failures.check(
        TriMesh::its_number_of_patches(repaired) == shell_count
            && size_t(TriMesh::calculate_stats(repaired).number_of_parts) == shell_count,
        "repair: parts of the imported mesh",
        context
    );
}

std::string case_name(const char* kind, const unsigned seed, const int variant)
{
    return std::string(kind)
        + " seed "
        + std::to_string(seed)
        + " variant "
        + std::to_string(variant);
}

/**
 * @brief The parts of a mesh, described by geometry only (independent of the face order and vertex numbering).
 */
struct Parts
{
    GeometricPartition sequential;
    GeometricPartition parallel;
    GeometricPartition split;
    size_t statistics_parts{0};
    size_t open_edges{0};
    size_t opposite_open_edges{0};

    bool operator==(const Parts& other) const = default;
};

Parts parts_of(const indexed_triangle_set& its)
{
    Parts parts;
    parts.sequential = geometric_partition(
        its,
        index_partition(TriMesh::its_face_neighbors(its, TriMesh::NeighborOrientation::Any)),
        true
    );
    parts.parallel = geometric_partition(
        its,
        index_partition(TriMesh::its_face_neighbors_par(its, TriMesh::NeighborOrientation::Any)),
        true
    );
    parts.split                           = geometric_partition(its, split_partition(its), true);
    const Domain::TriangleMeshStats stats = TriMesh::calculate_stats(its);
    parts.statistics_parts                = size_t(stats.number_of_parts);
    parts.open_edges                      = stats.open_edges;
    parts.opposite_open_edges = TriMesh::its_num_open_edges(TriMesh::its_face_neighbors_par(its));
    return parts;
}

/**
 * @brief Checks that the parts do not depend on the face order and the vertex numbering.
 */
void check_order_independence(
    const ShellMesh& mesh,
    std::mt19937& rng,
    Failures& failures,
    const std::string& context
)
{
    const Parts reference = parts_of(to_its(mesh));
    for (int i = 0; i < 3; ++i) {
        const Parts parts = parts_of(to_its(shuffled(mesh, rng)));
        failures.check(parts.sequential == reference.sequential, "G1: index (sequential)", context);
        failures.check(parts.parallel == reference.parallel, "G1: index (parallel)", context);
        failures.check(parts.split == reference.split, "G1: Split", context);
        failures.check(
            parts.statistics_parts == reference.statistics_parts
                && parts.open_edges == reference.open_edges
                && parts.opposite_open_edges == reference.opposite_open_edges,
            "G1: statistics",
            context
        );
    }
}

/**
 * @brief Perturbs a mesh of shells out of G2: reversed, removed, copied and degenerate faces, copies in another
 * vertex fan, and fans of faces around an edge between a vertex and its copy at the same position (zero length).
 */
ShellMesh perturbed(ShellMesh mesh, std::mt19937& rng)
{
    std::bernoulli_distribution flip(0.04);
    std::bernoulli_distribution remove(0.03);
    std::bernoulli_distribution copy(0.08);
    std::bernoulli_distribution own_vertex(0.5);
    std::bernoulli_distribution degenerate(0.02);
    std::bernoulli_distribution collapsed(0.02);
    ShellMesh result;
    result.vertices    = mesh.vertices;
    result.shell_count = mesh.shell_count;
    const auto add     = [&result](const Index3& face, const int shell)
    {
        result.faces.push_back(face);
        result.shells.push_back(shell);
    };
    for (size_t face = 0; face < mesh.faces.size(); ++face) {
        Index3 indices  = mesh.faces[face];
        const int shell = mesh.shells[face];
        if (remove(rng)) {
            continue;
        }
        if (flip(rng)) {
            std::swap(indices[1], indices[2]);
        }
        add(indices, shell);
        if (copy(rng)) {
            Index3 copied = indices;
            if (own_vertex(rng)) {
                // The same position, another vertex index.
                const int corner = std::uniform_int_distribution<int>(0, 2)(rng);
                copied[corner]   = int(result.vertices.size());
                result.vertices.push_back(result.vertices[size_t(indices[corner])]);
            }
            add(copied, shell);
        }
        if (degenerate(rng)) {
            add(Index3{indices[0], indices[1], indices[0]}, shell);
        }
        if (collapsed(rng)) {
            // The renumbering of shuffled() swaps the end points of the edge in half of the cases.
            const int vertex = indices[0];
            const int copy   = int(result.vertices.size());
            result.vertices.push_back(result.vertices[size_t(vertex)]);
            const int count = std::uniform_int_distribution<int>(3, 5)(rng);
            for (int i = 0; i < count; ++i) {
                const int choice = std::uniform_int_distribution<int>(0, 2)(rng);
                int opposite     = choice < 2 ?
                        indices[choice + 1] :
                        std::uniform_int_distribution<int>(0, int(mesh.vertices.size()) - 1)(rng);
                if (opposite == vertex) {
                    opposite = indices[1];
                }
                const bool forward = std::bernoulli_distribution(0.5)(rng);
                add(forward ? Index3{vertex, copy, opposite} : Index3{copy, vertex, opposite},
                    shell);
            }
        }
    }
    return result;
}

/**
 * @brief The mesh has an edge of more than two faces whose end points are distinct vertices at the same position.
 */
bool has_collapsed_shared_edge(const ShellMesh& mesh)
{
    std::map<std::pair<int, int>, int> face_counts;
    for (const Index3& face : mesh.faces) {
        for (int i = 0; i < 3; ++i) {
            const int a = face[i];
            const int b = face[(i + 1) % 3];
            if (a != b
                && mesh.vertices[size_t(a)] == mesh.vertices[size_t(b)]
                && ++face_counts[{std::min(a, b), std::max(a, b)}] == 3)
            {
                return true;
            }
        }
    }
    return false;
}

/**
 * @brief A mesh of tetrahedra given by their vertices, each tetrahedron oriented outward or reversed.
 */
ShellMesh tetrahedra(
    const std::vector<Vec3f>& vertices,
    const std::vector<std::array<int, 4>>& corners,
    const std::vector<bool>& reversed
)
{
    ShellMesh mesh;
    mesh.vertices    = vertices;
    mesh.shell_count = int(corners.size());
    for (size_t t = 0; t < corners.size(); ++t) {
        for (int omitted = 0; omitted < 4; ++omitted) {
            std::array<int, 3> face{};
            int count = 0;
            for (int i = 0; i < 4; ++i) {
                if (i != omitted) {
                    face[count++] = corners[t][i];
                }
            }
            const Vec3f& a = vertices[size_t(face[0])];
            const Vec3f normal =
                (vertices[size_t(face[1])] - a).cross(vertices[size_t(face[2])] - a);
            const bool inward = normal.dot(vertices[size_t(corners[t][omitted])] - a) > 0.f;
            if (inward != reversed[t]) {
                std::swap(face[1], face[2]);
            }
            mesh.faces.push_back({face[0], face[1], face[2]});
            mesh.shells.push_back(int(t));
        }
    }
    return mesh;
}

/**
 * @brief The edge-only fixture of review round 2 of the pull request: tetrahedra (O, Z, P, Q) and (O, Z, P', Q'),
 * where the primes denote a rotation by 180 degrees about the Z axis, and on the edges OP, ZP, OP' and ZP' one more
 * tetrahedron each. Each face O Z P and O Z P' has all its edges shared with other shells.
 */
ShellMesh review_edge_only_tetrahedra(const std::vector<bool>& reversed)
{
    const std::vector<Vec3f> vertices{
        {0.f, 0.f, 0.f},
        {0.f, 0.f, 10.f},
        {10.f, 3.f, 5.f},
        {10.f, -3.f, 5.f},
        {-10.f, -3.f, 5.f},
        {-10.f, 3.f, 5.f},
        {4.f, 3.f, 1.f},
        {6.f, 4.f, 1.f},
        {4.f, 3.f, 9.f},
        {6.f, 4.f, 9.f},
        {-4.f, -3.f, 1.f},
        {-6.f, -4.f, 1.f},
        {-4.f, -3.f, 9.f},
        {-6.f, -4.f, 9.f},
    };
    // O = 0, Z = 1, P = 2, Q = 3, P' = 4, Q' = 5.
    const std::vector<std::array<int, 4>> corners{
        {0, 1, 2, 3},
        {0, 1, 4, 5},
        {0, 2, 6, 7},
        {1, 2, 8, 9},
        {0, 4, 10, 11},
        {1, 4, 12, 13},
    };
    return tetrahedra(vertices, corners, reversed);
}

} // namespace

TEST_CASE(
    "Generated shells touching along edges and at vertices are separate parts",
    "[its][face_neighbors][generated]"
)
{
    struct Variant
    {
        const char* name;
        Arrangement arrangement;
    };

    const std::vector<Variant> variants{
        {"outward grid", {false, 0., 0., 0.f, false}},
        {"reversed grid", {false, 1., 0., 0.f, false}},
        {"mixed grid", {false, 0.5, 0., 0.f, false}},
        {"mixed grid, split vertices", {false, 0.5, 0.2, 0.f, false}},
        {"mixed jittered", {false, 0.5, 0., 0.15f, true}},
        {"reversed jittered", {false, 1., 0., 0.15f, true}},
        {"mixed transformed", {false, 0.5, 0., 0.f, true}},
    };
    Failures failures;
    Coverage coverage;
    for (unsigned seed = 1; seed <= 1000; ++seed) {
        for (int variant = 0; variant < int(variants.size()); ++variant) {
            std::mt19937 rng(seed * 7919u + unsigned(variant));
            ShellMesh mesh = generate_shells(rng, variants[size_t(variant)].arrangement);
            if (mesh.faces.empty()) {
                continue;
            }
            mesh = shuffled(mesh, rng);
            check_shells(mesh, failures, case_name(variants[size_t(variant)].name, seed, variant));
            // A shell is reversed if its signed volume is negative.
            std::vector<bool> reversed_shells(size_t(mesh.shell_count), false);
            std::vector<double> volume(size_t(mesh.shell_count), 0.);
            for (size_t face = 0; face < mesh.faces.size(); ++face) {
                const Eigen::Vector3d a = mesh.vertices[size_t(mesh.faces[face][0])].cast<double>();
                const Eigen::Vector3d b = mesh.vertices[size_t(mesh.faces[face][1])].cast<double>();
                const Eigen::Vector3d c = mesh.vertices[size_t(mesh.faces[face][2])].cast<double>();
                volume[size_t(mesh.shells[face])] += a.dot(b.cross(c));
            }
            for (size_t shell = 0; shell < volume.size(); ++shell) {
                reversed_shells[shell] = volume[shell] < 0.;
            }
            add_coverage(mesh, reversed_shells, coverage);
        }
    }
    INFO(failures.report());
    WARN(
        "G2: "
        << coverage.meshes
        << " meshes, "
        << coverage.faces
        << " faces; meshes with an edge of three or more "
        << "shells: "
        << coverage.three_shells_on_edge
        << ", with an edge of only reversed shells: "
        << coverage.reversed_on_edge
        << ", with an edge of shells of both orientations: "
        << coverage.mixed_on_edge
        << ", with a face whose edges are all shared with other shells: "
        << coverage.enclosed_face
        << "\n"
        << failures.report()
    );
    CHECK(failures.total() == 0);
    CHECK(coverage.meshes > 6000);
    CHECK(coverage.three_shells_on_edge > 1000);
    CHECK(coverage.reversed_on_edge > 2000);
    CHECK(coverage.mixed_on_edge > 2000);
    CHECK(coverage.enclosed_face > 1000);
}

TEST_CASE(
    "Review fixture: edge-only tetrahedra in every orientation are separate parts",
    "[its][face_neighbors][generated]"
)
{
    Failures failures;
    std::mt19937 rng(449);
    for (unsigned mask = 0; mask < 64; ++mask) {
        std::vector<bool> reversed(6);
        for (int t = 0; t < 6; ++t) {
            reversed[size_t(t)] = (mask >> t) & 1u;
        }
        const ShellMesh mesh = review_edge_only_tetrahedra(reversed);
        check_shells(mesh, failures, "orientation mask " + std::to_string(mask) + ", given order");
        for (int i = 0; i < 8; ++i) {
            check_shells(
                shuffled(mesh, rng),
                failures,
                "orientation mask " + std::to_string(mask) + ", order " + std::to_string(i)
            );
        }
    }
    INFO(failures.report());
    CHECK(failures.total() == 0);
}

TEST_CASE(
    "Review fixture: coincident faces of different vertex fans give parts independent of the face order",
    "[its][face_neighbors][generated]"
)
{
    ShellMesh mesh;
    mesh.vertices = {
        {0.f, 0.f, 0.f},
        {0.f, 0.f, 10.f},
        {10.f, 0.f, 5.f},
        {10.f, 0.f, 5.f},
        {10.f, 2.f, 5.f},
        {10.f, 4.f, 5.f},
        {9.f, -2.f, 4.f},
    };
    mesh.faces        = {{1, 0, 2}, {1, 0, 3}, {0, 1, 4}, {0, 1, 5}, {2, 0, 4}, {0, 2, 6}};
    mesh.shells       = {0, 0, 0, 0, 0, 0};
    mesh.shell_count  = 1;
    ShellMesh swapped = mesh;
    std::swap(swapped.faces[0], swapped.faces[1]);
    CHECK(parts_of(to_its(mesh)) == parts_of(to_its(swapped)));

    Failures failures;
    std::mt19937 rng(476);
    for (int i = 0; i < 20; ++i) {
        check_order_independence(mesh, rng, failures, "order " + std::to_string(i));
    }
    INFO(failures.report());
    CHECK(failures.total() == 0);
}

TEST_CASE(
    "Review fixture: tetrahedra sharing a face give parts independent of the face order",
    "[its][face_neighbors][generated]"
)
{
    Failures failures;
    std::mt19937 rng(2);
    for (unsigned mask = 0; mask < 4; ++mask) {
        // Two tetrahedra sharing the face (0,0,0), (10,0,0), (0,10,0), with tips at (0,0,10) and (0,0,-10).
        const ShellMesh mesh = tetrahedra(
            {{0.f, 0.f, 0.f},
             {10.f, 0.f, 0.f},
             {0.f, 10.f, 0.f},
             {0.f, 0.f, 10.f},
             {0.f, 0.f, -10.f}},
            {{0, 1, 2, 3}, {0, 1, 2, 4}},
            {bool(mask & 1u), bool(mask & 2u)}
        );
        for (int i = 0; i < 10; ++i) {
            check_order_independence(
                mesh,
                rng,
                failures,
                "orientation mask " + std::to_string(mask)
            );
        }
    }
    INFO(failures.report());
    CHECK(failures.total() == 0);
}

TEST_CASE(
    "Generated meshes outside of closed shells give parts independent of the face order",
    "[its][face_neighbors][generated]"
)
{
    Failures failures;
    size_t collapsed_meshes = 0;
    for (unsigned seed = 1; seed <= 1000; ++seed) {
        std::mt19937 rng(seed * 104729u);
        Arrangement arrangement;
        arrangement.share_faces = seed % 2 == 0;
        arrangement.jitter      = seed % 3 == 0 ? 0.15f : 0.f;
        const ShellMesh mesh    = perturbed(generate_shells(rng, arrangement), rng);
        if (mesh.faces.empty()) {
            continue;
        }
        collapsed_meshes += has_collapsed_shared_edge(mesh);
        check_order_independence(mesh, rng, failures, case_name("perturbed", seed, 0));
    }
    INFO(failures.report());
    INFO("meshes with a collapsed edge of more than two faces: " << collapsed_meshes);
    CHECK(collapsed_meshes >= 500);
    WARN("G1:\n" << failures.report());
    CHECK(failures.total() == 0);
}
