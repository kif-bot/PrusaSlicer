// Reproducer and benchmark for the parallel face neighbor index (#448), not part of the repository.
// It uses only the API common to the commits before and after the rewrite of the index, so it builds on both.
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <numbers>
#include <random>
#include <vector>

using namespace Slic3r;
namespace TriMesh = Biz::Algorithms::TriangleMesh;

namespace {

int env_int(const char* name, const int fallback)
{
    const char* value = std::getenv(name);
    return value != nullptr ? std::atoi(value) : fallback;
}

// Unit cubes in an n x n x n grid, all cells (sharing faces) or only the cells with an even coordinate sum
// (touching along edges), vertices merged, faces shuffled.
indexed_triangle_set cube_grid(const int n, const bool checker, const unsigned seed)
{
    const indexed_triangle_set cube = TriMesh::its_make_cube(1., 1., 1.);
    indexed_triangle_set grid;
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) {
                if (checker && (x + y + z) % 2 != 0)
                    continue;
                indexed_triangle_set cell = cube;
                for (auto& v : cell.vertices)
                    v += Domain::Vec3f(float(x), float(y), float(z));
                Domain::its_merge(grid, cell);
            }
    TriMesh::its_merge_vertices(grid);
    std::mt19937 rng(seed);
    std::shuffle(grid.indices.begin(), grid.indices.end(), rng);
    return grid;
}

double best_ms(const std::function<void()>& fn, const int repeats)
{
    double best = 1e30;
    for (int i = 0; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        fn();
        best = std::min(
            best,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()
        );
    }
    return best;
}

} // namespace

// RACE_N grid size (default 16), RACE_RUNS runs per mesh (default 20).
TEST_CASE("Parallel against sequential face neighbor index", "[.race]")
{
    const int n    = env_int("RACE_N", 16);
    const int runs = env_int("RACE_RUNS", 20);
    for (const bool checker : {false, true}) {
        const indexed_triangle_set its = cube_grid(n, checker, 448);
        const std::vector<Domain::Index3> sequential = TriMesh::its_face_neighbors(its);
        const size_t sequential_patches = TriMesh::its_number_of_patches(its, sequential);
        int index_mismatches = 0;
        std::map<size_t, int> patch_counts;
        for (int run = 0; run < runs; ++run) {
            index_mismatches += TriMesh::its_face_neighbors_par(its) != sequential;
            ++patch_counts[TriMesh::its_number_of_patches(its)];
        }
        std::printf(
            "RACE %s n=%d faces=%zu runs=%d: its_face_neighbors_par() != its_face_neighbors() in %d runs; "
            "its_number_of_patches() with the sequential index: %zu, with the default (parallel) index:",
            checker ? "checker" : "voxels", n, its.indices.size(), runs, index_mismatches, sequential_patches
        );
        for (const auto& [patches, count] : patch_counts)
            std::printf(" %zu (%dx)", patches, count);
        std::printf("\n");
        CHECK(index_mismatches == 0);
        CHECK(patch_counts.size() == 1);
        CHECK(patch_counts.begin()->first == sequential_patches);
    }
}

TEST_CASE("Parallel face neighbor index benchmark", "[.bench]")
{
    const int repeats = env_int("BENCH_REPEATS", 7);
    const auto run = [repeats](const char* name, const indexed_triangle_set& its)
    {
        size_t sink = 0;
        const double seq   = best_ms([&] { sink += TriMesh::its_face_neighbors(its).size(); }, repeats);
        const double par   = best_ms([&] { sink += TriMesh::its_face_neighbors_par(its).size(); }, repeats);
        size_t patches     = 0;
        const double patch = best_ms([&] { patches = TriMesh::its_number_of_patches(its); }, repeats);
        bool splittable    = false;
        const double split = best_ms([&] { splittable = TriMesh::its_is_splittable(its); }, repeats);
        std::printf(
            "BENCH %-8s faces=%zu its_face_neighbors=%.1fms its_face_neighbors_par=%.1fms "
            "its_number_of_patches=%.1fms(%zu) its_is_splittable=%.1fms(%d) [%zu]\n",
            name, its.indices.size(), seq, par, patch, patches, split, int(splittable), sink % 2
        );
    };
    run("sphere", TriMesh::its_make_sphere(10., 2. * std::numbers::pi / 1500.));
    run("voxels", cube_grid(40, false, 1));
    run("checker", cube_grid(40, true, 1));
}
