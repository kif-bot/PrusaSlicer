#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

using namespace Slic3r;

namespace fs = boost::filesystem;

namespace {

using Vertex   = std::array<float, 3>;
using Triangle = std::array<Vertex, 3>;

/**
 * @brief Writes the triangles into a binary STL file as they are, without any vertex sharing.
 */
void write_binary_stl(const fs::path& path, const std::vector<Triangle>& triangles)
{
    // The paths are UTF-8 encoded (see ScopedTempDir), as the STL importer expects them.
    boost::nowide::ofstream stream(path.string(), std::ios::binary);
    REQUIRE(stream.is_open());
    const std::string header(80, ' ');
    stream.write(header.data(), header.size());

    const auto write_u32 = [&stream](const std::uint32_t value)
    {
        const std::array<char, 4> bytes{
            static_cast<char>(value & 0xff),
            static_cast<char>((value >> 8) & 0xff),
            static_cast<char>((value >> 16) & 0xff),
            static_cast<char>((value >> 24) & 0xff)
        };
        stream.write(bytes.data(), bytes.size());
    };
    const auto write_float = [&write_u32](const float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        write_u32(bits);
    };

    write_u32(static_cast<std::uint32_t>(triangles.size()));
    for (const Triangle& triangle : triangles) {
        // The normal is recalculated on import.
        for (int i = 0; i < 3; ++i) {
            write_float(0.f);
        }
        for (const Vertex& vertex : triangle) {
            for (const float coordinate : vertex) {
                write_float(coordinate);
            }
        }
        const std::array<char, 2> attribute_byte_count{0, 0};
        stream.write(attribute_byte_count.data(), attribute_byte_count.size());
    }

    stream.close();
    REQUIRE(stream);
}

/**
 * @brief Triangulated surface of a size x size x size cube, without its bottom face.
 */
std::vector<Triangle> open_cube_without_bottom(const float size)
{
    const auto vertex = [size](const int x, const int y, const int z)
    { return Vertex{x * size, y * size, z * size}; };

    const std::array<std::array<Vertex, 4>, 5> quads{{
        {vertex(0, 0, 1), vertex(1, 0, 1), vertex(1, 1, 1), vertex(0, 1, 1)},
        {vertex(0, 0, 0), vertex(1, 0, 0), vertex(1, 0, 1), vertex(0, 0, 1)},
        {vertex(0, 1, 0), vertex(0, 1, 1), vertex(1, 1, 1), vertex(1, 1, 0)},
        {vertex(0, 0, 0), vertex(0, 0, 1), vertex(0, 1, 1), vertex(0, 1, 0)},
        {vertex(1, 0, 0), vertex(1, 1, 0), vertex(1, 1, 1), vertex(1, 0, 1)},
    }};

    std::vector<Triangle> triangles;
    for (const std::array<Vertex, 4>& quad : quads) {
        triangles.push_back({quad[0], quad[1], quad[2]});
        triangles.push_back({quad[0], quad[2], quad[3]});
    }
    return triangles;
}

/**
 * @brief A 20 mm cube with a damaged bottom face: one of its triangles is replaced by
 * overlapping triangles with a sliver, which leaves the mesh non-manifold and non-orientable.
 */
std::vector<Triangle> cube_with_sliver_in_bottom_face()
{
    std::vector<Triangle> triangles = open_cube_without_bottom(20.f);

    const Vertex corner_a{0.f, 0.f, 0.f};
    const Vertex corner_b{0.f, 20.f, 0.f};
    const Vertex corner_c{20.f, 20.f, 0.f};
    const Vertex corner_d{20.f, 0.f, 0.f};
    const Vertex middle{10.f, 20.f, 0.f};
    const Vertex middle_below{10.f, 20.f, -1e-3f};

    triangles.push_back({corner_a, corner_b, middle});
    triangles.push_back({corner_a, middle_below, corner_c});
    triangles.push_back({corner_a, corner_c, corner_d});
    triangles.push_back({middle, middle_below, corner_b});
    triangles.push_back({middle_below, middle, corner_c});
    return triangles;
}

/**
 * @brief A Moebius strip: a single connected, non-orientable surface.
 */
std::vector<Triangle> moebius_strip()
{
    constexpr int segment_count = 24;
    constexpr double radius     = 20.;
    constexpr double half_width = 3.;

    const auto edge_vertex = [](const int segment, const double side)
    {
        const double angle    = 2. * std::numbers::pi * segment / segment_count;
        const double offset   = side * half_width;
        const double distance = radius + offset * std::cos(angle / 2.);
        return Vertex{
            static_cast<float>(distance * std::cos(angle)),
            static_cast<float>(distance * std::sin(angle)),
            static_cast<float>(10. + offset * std::sin(angle / 2.))
        };
    };

    std::vector<Triangle> triangles;
    for (int segment = 0; segment < segment_count; ++segment) {
        const Vertex a0 = edge_vertex(segment, -1.);
        const Vertex a1 = edge_vertex(segment, 1.);
        // The half twist connects the last segment to the first one with swapped edges.
        const bool last = segment + 1 == segment_count;
        const Vertex b0 = last ? edge_vertex(0, 1.) : edge_vertex(segment + 1, -1.);
        const Vertex b1 = last ? edge_vertex(0, -1.) : edge_vertex(segment + 1, 1.);
        triangles.push_back({a0, b0, b1});
        triangles.push_back({a0, b1, a1});
    }
    return triangles;
}

/**
 * @brief Reverses the winding of the triangle with the given index.
 */
std::vector<Triangle> with_reversed_triangle(std::vector<Triangle> triangles, const size_t index)
{
    std::swap(triangles[index][1], triangles[index][2]);
    return triangles;
}

/**
 * @brief Moves the triangles by the given offset.
 */
std::vector<Triangle> translated(std::vector<Triangle> triangles, const Vertex& offset)
{
    for (Triangle& triangle : triangles) {
        for (Vertex& vertex : triangle) {
            for (int i = 0; i < 3; ++i) {
                vertex[i] += offset[i];
            }
        }
    }
    return triangles;
}

/**
 * @brief Two tetrahedra sharing the edge from (0, 0, 0) to (0, 0, 10) and nothing else, with the
 * facets oriented outwards. The first two facets of each tetrahedron contain the shared edge. In
 * the first tetrahedron, facet 0 runs along the edge upwards and facet 1 downwards, the second
 * tetrahedron is mirrored, so there it is the other way around.
 */
std::array<std::vector<Triangle>, 2> tetrahedra_sharing_edge()
{
    const Vertex bottom{0.f, 0.f, 0.f};
    const Vertex top{0.f, 0.f, 10.f};
    std::array<std::vector<Triangle>, 2> tetrahedra;
    for (int i = 0; i < 2; ++i) {
        const bool mirrored = i == 1;
        const float x       = mirrored ? -10.f : 10.f;
        const Vertex front{x, -3.f, 5.f};
        const Vertex back{x, 3.f, 5.f};
        const auto facet = [mirrored](const Vertex& a, const Vertex& b, const Vertex& c)
        { return mirrored ? Triangle{a, c, b} : Triangle{a, b, c}; };
        tetrahedra[i] = {
            facet(bottom, top, back),
            facet(top, bottom, front),
            facet(bottom, back, front),
            facet(top, front, back),
        };
    }
    return tetrahedra;
}

/**
 * @brief Concatenates the triangles of two meshes into one mesh.
 */
std::vector<Triangle> joined(std::vector<Triangle> first, const std::vector<Triangle>& second)
{
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

/**
 * @brief Redirects the process standard output into a temporary file for the lifetime of the
 * object, so that output printed with printf() by C code is captured as well.
 */
class ScopedStdoutCapture final
{
public:
    explicit ScopedStdoutCapture(fs::path capture_path) : m_capture_path(std::move(capture_path))
    {
        std::FILE* capture_file = boost::nowide::fopen(m_capture_path.string().c_str(), "wb");
        REQUIRE(capture_file != nullptr);

        std::fflush(stdout);
        m_saved_stdout       = dup(fileno(stdout));
        const int redirected = dup2(fileno(capture_file), fileno(stdout));
        std::fclose(capture_file);
        REQUIRE(m_saved_stdout >= 0);
        REQUIRE(redirected >= 0);
    }

    ~ScopedStdoutCapture()
    {
        restore();
    }

    ScopedStdoutCapture(const ScopedStdoutCapture&)            = delete;
    ScopedStdoutCapture& operator=(const ScopedStdoutCapture&) = delete;

    std::string finish()
    {
        restore();
        boost::nowide::ifstream stream(m_capture_path.string(), std::ios::binary);
        REQUIRE(stream.is_open());
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

private:
    void restore()
    {
        if (m_saved_stdout < 0) {
            return;
        }
        std::fflush(stdout);
        dup2(m_saved_stdout, fileno(stdout));
        close(m_saved_stdout);
        m_saved_stdout = -1;
    }

    fs::path m_capture_path;
    int m_saved_stdout{-1};
};

class ScopedTempDir final
{
public:
    ScopedTempDir()
    {
        // Let boost::filesystem convert the paths from and to UTF-8 on all platforms, so that
        // path::string() gives the UTF-8 path the STL importer expects. The directory name
        // contains characters outside of ASCII to exercise that.
        boost::nowide::nowide_filesystem();
        m_path = fs::temp_directory_path()
            / fs::unique_path("slic3r-stl-test-\xC5\xBElu\xC5\xA5ou\xC4\x8Dk\xC3\xBD-%%%%-%%%%");
        fs::create_directories(m_path);
    }

    ~ScopedTempDir()
    {
        boost::system::error_code ec;
        fs::remove_all(m_path, ec);
    }

    ScopedTempDir(const ScopedTempDir&)            = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;

    const fs::path& path() const
    {
        return m_path;
    }

private:
    fs::path m_path;
};

} // namespace

TEST_CASE("STL import counts the parts of a non-orientable mesh", "[stl]")
{
    const ScopedTempDir temp_dir;
    const fs::path stl_path = temp_dir.path() / "mesh.stl";

    SECTION("Moebius strip")
    {
        write_binary_stl(stl_path, moebius_strip());
    }
    SECTION("cube with a sliver in its bottom face")
    {
        write_binary_stl(stl_path, cube_with_sliver_in_bottom_face());
    }

    const auto mesh = Biz::load_stl(stl_path.string());
    REQUIRE(mesh);
    CHECK_FALSE(mesh->stats().manifold());
    CHECK(mesh->stats().number_of_parts == 1);
}

TEST_CASE("STL import counts the parts independently of the facet winding", "[stl]")
{
    const ScopedTempDir temp_dir;
    const fs::path stl_path = temp_dir.path() / "mesh.stl";
    // A triangle in the middle of the strip, so that its reversed winding contradicts the
    // orientation propagated from both of its sides.
    constexpr size_t reversed_triangle = 12;
    const Vertex far_away{100.f, 0.f, 0.f};

    int expected_parts = 0;
    SECTION("Moebius strip with a reversed triangle")
    {
        write_binary_stl(stl_path, with_reversed_triangle(moebius_strip(), reversed_triangle));
        expected_parts = 1;
    }
    SECTION("Moebius strip and a separate open cube")
    {
        write_binary_stl(
            stl_path,
            joined(moebius_strip(), translated(open_cube_without_bottom(10.f), far_away))
        );
        expected_parts = 2;
    }
    SECTION("Moebius strip with a reversed triangle and a separate cube with a sliver")
    {
        write_binary_stl(
            stl_path,
            joined(
                with_reversed_triangle(moebius_strip(), reversed_triangle),
                translated(cube_with_sliver_in_bottom_face(), far_away)
            )
        );
        expected_parts = 2;
    }

    const auto mesh = Biz::load_stl(stl_path.string());
    REQUIRE(mesh);
    CHECK_FALSE(mesh->stats().manifold());
    CHECK(mesh->stats().number_of_parts == expected_parts);
}

TEST_CASE("STL import separates shells touching along an edge for any facet order", "[stl]")
{
    const ScopedTempDir temp_dir;
    const fs::path stl_path                               = temp_dir.path() / "mesh.stl";
    const std::array<std::vector<Triangle>, 2> tetrahedra = tetrahedra_sharing_edge();
    const std::vector<Triangle>& first                    = tetrahedra[0];
    const std::vector<Triangle>& second                   = tetrahedra[1];

    SECTION("one tetrahedron after the other")
    {
        write_binary_stl(stl_path, joined(first, second));
    }
    SECTION("facets running along the shared edge in opposite directions next to each other")
    {
        write_binary_stl(
            stl_path,
            {first[0], second[0], first[1], second[1], first[2], second[2], first[3], second[3]}
        );
    }
    SECTION("facets running along the shared edge in the same direction next to each other")
    {
        write_binary_stl(
            stl_path,
            {first[0], second[1], first[1], second[0], second[3], first[2], first[3], second[2]}
        );
    }

    const auto mesh = Biz::load_stl(stl_path.string());
    REQUIRE(mesh);
    CHECK(mesh->stats().number_of_parts == 2);
    CHECK(mesh->stats().manifold());
    CHECK(mesh->stats().repaired_errors.facets_reversed == 0);
    // Each tetrahedron has the volume of 100 mm^3, none of them was turned inside out.
    CHECK(std::abs(mesh->stats().volume - 200.f) < 1e-3f);
}

TEST_CASE("STL import separates reversed shells touching along an edge", "[stl]")
{
    const ScopedTempDir temp_dir;
    const fs::path stl_path                               = temp_dir.path() / "mesh.stl";
    const std::array<std::vector<Triangle>, 2> tetrahedra = tetrahedra_sharing_edge();
    // Both tetrahedra face inwards. An outward tetrahedron far away keeps the total volume positive, so that
    // the repair does not reverse all the facets.
    std::vector<Triangle> reversed = joined(tetrahedra[0], tetrahedra[1]);
    for (size_t i = 0; i < reversed.size(); ++i) {
        reversed = with_reversed_triangle(reversed, i);
    }
    const Vertex apex{100.f, 0.f, 0.f};
    const std::vector<Triangle> far_tetrahedron{
        {apex, Vertex{100.f, 30.f, 0.f}, Vertex{130.f, 0.f, 0.f}},
        {apex, Vertex{130.f, 0.f, 0.f}, Vertex{100.f, 0.f, 30.f}},
        {apex, Vertex{100.f, 0.f, 30.f}, Vertex{100.f, 30.f, 0.f}},
        {Vertex{130.f, 0.f, 0.f}, Vertex{100.f, 30.f, 0.f}, Vertex{100.f, 0.f, 30.f}},
    };
    write_binary_stl(stl_path, joined(reversed, far_tetrahedron));

    const auto mesh = Biz::load_stl(stl_path.string());
    REQUIRE(mesh);
    CHECK(mesh->stats().number_of_parts == 3);
    CHECK(mesh->stats().manifold());
    // 4500 mm^3 of the outward tetrahedron minus 100 mm^3 of each of the inward ones.
    CHECK(std::abs(mesh->stats().volume - 4300.f) < 1e-2f);
}

TEST_CASE("STL import of a non-manifold mesh does not print to the standard output", "[stl]")
{
    const ScopedTempDir temp_dir;
    const fs::path stl_path = temp_dir.path() / "mesh.stl";
    write_binary_stl(stl_path, cube_with_sliver_in_bottom_face());

    ScopedStdoutCapture capture(temp_dir.path() / "stdout.txt");
    const auto mesh                   = Biz::load_stl(stl_path.string());
    const std::string captured_stdout = capture.finish();

    REQUIRE(mesh);
    CHECK(captured_stdout.empty());
}

TEST_CASE("STL export reports a failure to write into an opened file", "[stl]")
{
    // Writing into /dev/full fails with ENOSPC, after the file was opened successfully.
    const fs::path full_device{"/dev/full"};
    boost::system::error_code ec;
    if (!fs::exists(full_device, ec)) {
        SKIP("This platform has no /dev/full device.");
    }

    const ScopedTempDir temp_dir;
    const fs::path stl_path = temp_dir.path() / "mesh.stl";
    // A size whose coordinates contain a byte above 127, so that admesh detects a binary STL.
    write_binary_stl(stl_path, open_cube_without_bottom(20.f));
    const auto mesh = Biz::load_stl(stl_path.string());
    REQUIRE(mesh);

    bool binary = false;
    SECTION("binary")
    {
        binary = true;
    }
    SECTION("ASCII")
    {
        binary = false;
    }

    CHECK(Biz::store_stl((temp_dir.path() / "exported.stl").string(), *mesh, binary, "mesh"));
    CHECK_FALSE(Biz::store_stl(full_device.string(), *mesh, binary, "mesh"));
}
