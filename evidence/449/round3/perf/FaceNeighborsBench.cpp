// Micro benchmark of the face neighbor index, not part of the repository.
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <functional>
#include <numbers>
#include <vector>

using namespace Slic3r;
namespace TriMesh = Biz::Algorithms::TriangleMesh;

static double best_ms(const std::function<void()>& fn, int repeats = 5)
{
    double best = 1e30;
    for (int i = 0; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        fn();
        const auto end = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double, std::milli>(end - start).count());
    }
    return best;
}

// n x n x n unit cubes, neighboring cubes sharing faces (vertices merged): every inner edge is non-manifold.
static indexed_triangle_set voxel_grid(int n)
{
    indexed_triangle_set out;
    const indexed_triangle_set cube = TriMesh::its_make_cube(1., 1., 1.);
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) {
                indexed_triangle_set c = cube;
                for (auto& v : c.vertices)
                    v += Domain::Vec3f(float(x), float(y), float(z));
                Domain::its_merge(out, c);
            }
    TriMesh::its_merge_vertices(out);
    return out;
}

// n x n x n cells, a unit cube in every cell with an even coordinate sum: the cubes touch only along edges and at
// vertices (vertices merged), so every inner edge is shared by two cubes. Optionally all cubes reversed.
static indexed_triangle_set checker_grid(int n, bool reversed)
{
    indexed_triangle_set out;
    const indexed_triangle_set cube = TriMesh::its_make_cube(1., 1., 1.);
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) {
                if ((x + y + z) % 2 != 0)
                    continue;
                indexed_triangle_set c = cube;
                for (auto& v : c.vertices)
                    v += Domain::Vec3f(float(x), float(y), float(z));
                if (reversed)
                    for (auto& f : c.indices)
                        std::swap(f[1], f[2]);
                Domain::its_merge(out, c);
            }
    TriMesh::its_merge_vertices(out);
    return out;
}

static void run(const char* name, const indexed_triangle_set& its)
{
    size_t sink = 0;
    const double seq = best_ms([&] { sink += TriMesh::its_face_neighbors(its).size(); });
    const double par = best_ms([&] { sink += TriMesh::its_face_neighbors_par(its).size(); });
    int parts = 0;
    const double stats = best_ms([&] { parts = TriMesh::calculate_stats(its).number_of_parts; });
    size_t patches = 0;
    const double patch = best_ms([&] { patches = TriMesh::its_number_of_patches(its); });
    std::vector<stl_facet> facets;
    for (const auto& f : its.indices) {
        stl_facet facet{};
        for (int i = 0; i < 3; ++i)
            facet.vertex[i] = its.vertices[f[i]];
        facet.normal = (facet.vertex[1] - facet.vertex[0]).cross(facet.vertex[2] - facet.vertex[0]).normalized();
        facets.push_back(facet);
    }
    const double exact = best_ms([&] {
        stl_file stl;
        stl.stats.type = inmemory;
        stl.stats.number_of_facets = uint32_t(facets.size());
        stl.stats.original_num_facets = int(facets.size());
        stl_allocate(&stl);
        stl.facet_start = facets;
        stl_check_facets_exact(&stl);
    }, 3);
    std::printf("BENCH %-12s stl_check_facets_exact=%.1fms\n", name, exact);
    int repaired_parts = 0;
    const double repair = best_ms([&] {
        std::vector<stl_facet> copy = facets;
        repaired_parts = TriMesh::construct(std::move(copy), true).stats().number_of_parts;
    }, 3);
    std::printf("BENCH %-12s facets=%zu its_face_neighbors=%.1fms its_face_neighbors_par=%.1fms calculate_stats=%.1fms(parts=%d) its_number_of_patches=%.1fms(%zu) construct_repair=%.1fms(parts=%d) [%zu]\n",
                name, its.indices.size(), seq, par, stats, parts, patch, patches, repair, repaired_parts, sink % 2);
}

TEST_CASE("Face neighbor index benchmark", "[.bench]")
{
    run("sphere", TriMesh::its_make_sphere(10., 2. * std::numbers::pi / 1500.));
    run("voxels", voxel_grid(40));
    run("checker", checker_grid(40, false));
    run("checker-rev", checker_grid(40, true));
}

// Repeats one measurement for a profiler: PROFILE_MESH=voxels|checker|sphere, PROFILE_WHAT=seq|par|stats.
TEST_CASE("Face neighbor index profile", "[.profile]")
{
    const char* mesh_name = std::getenv("PROFILE_MESH");
    const char* what_name = std::getenv("PROFILE_WHAT");
    const std::string mesh = mesh_name ? mesh_name : "voxels";
    const std::string what = what_name ? what_name : "seq";
    const indexed_triangle_set its = mesh == "sphere" ? TriMesh::its_make_sphere(10., 2. * std::numbers::pi / 1500.)
        : mesh == "checker"                            ? checker_grid(40, false)
                                                       : voxel_grid(40);
    size_t sink = 0;
    const double ms = best_ms([&] {
        if (what == "par")
            sink += TriMesh::its_face_neighbors_par(its).size();
        else if (what == "stats")
            sink += size_t(TriMesh::calculate_stats(its).number_of_parts);
        else
            sink += TriMesh::its_face_neighbors(its).size();
    }, 30);
    std::printf("PROFILE %s %s best=%.1fms [%zu]\n", mesh.c_str(), what.c_str(), ms, sink % 2);
}
