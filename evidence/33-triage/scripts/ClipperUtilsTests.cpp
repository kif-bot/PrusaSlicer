#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Slic3r::Domain::BoundingBox2crd;
using Slic3r::Domain::Point;
using Slic3r::Domain::Points;
using Slic3r::Domain::Polygon;
namespace ClipperUtils = Slic3r::Biz::Algorithms::ClipperUtils;

// Upstream prusa3d/PrusaSlicer#13356: the polygon lies left of and above the box, so nothing of it
// can contribute to a clipping operation inside the box.
TEST_CASE(
    "Clipping a polygon with a subject bounding box never returns one or two points",
    "[algorithms][algorithms-clipper-utils]"
)
{
    const Polygon polygon{
        Point{-5253696, 6941803},  Point{-5390322, 7004051},  Point{-5529994, 7112838},
        Point{-5642583, 7262245},  Point{-5708854, 7426076},  Point{-5731772, 7600991},
        Point{-5710375, 7774699},  Point{-5643429, 7942791},  Point{-3001108, 11534999},
        Point{-2782155, 11687851}, Point{-2602580, 11739919}, Point{-2335818, 11727897},
        Point{-2161635, 11659878}, Point{-1955359, 11486297}, Point{-1830017, 11244692},
        Point{-1806677, 10973499}, Point{-1888105, 10716510}, Point{-4515353, 7139500},
        Point{-4638040, 7031082},  Point{-4773007, 6958051},  Point{-4924657, 6915497},
        Point{-5069276, 6907438},
    };
    const BoundingBox2crd bbox{Point{-1854941, 7335228}, Point{4734351, 9668157}};

    const Polygon result{ClipperUtils::clip_clipper_polygon_with_subject_bbox(polygon, bbox)};

    CHECK(result.points.size() != 1);
    CHECK(result.points.size() != 2);
    CHECK(result.empty());
}

TEST_CASE(
    "Clipping random polygons with a subject bounding box gives no degenerate polygons",
    "[algorithms][algorithms-clipper-utils]"
)
{
    std::mt19937 rng{13356};
    std::uniform_real_distribution<double> centre{-10., 10.};
    std::uniform_real_distribution<double> radius{0.5, 8.};
    std::uniform_real_distribution<double> radial{0.3, 1.};
    std::uniform_real_distribution<double> angle{0., 2. * std::numbers::pi};
    std::uniform_real_distribution<double> box_size{0.2, 8.};
    std::uniform_int_distribution<int> vertex_count{3, 24};
    const auto scaled = [](const double v) { return static_cast<Slic3r::Domain::coord_t>(std::lround(v * 1e6)); };

    size_t degenerate = 0;
    for (int i = 0; i < 20000; ++i) {
        const int count = vertex_count(rng);
        const double cx = centre(rng);
        const double cy = centre(rng);
        const double r = radius(rng);
        std::vector<double> angles(count);
        for (double& a : angles)
            a = angle(rng);
        std::sort(angles.begin(), angles.end());
        Points points;
        for (const double a : angles) {
            const double rr = r * radial(rng);
            points.emplace_back(scaled(cx + rr * std::cos(a)), scaled(cy + rr * std::sin(a)));
        }
        const double x0 = centre(rng);
        const double y0 = centre(rng);
        const BoundingBox2crd bbox{
            Point{scaled(x0), scaled(y0)}, Point{scaled(x0 + box_size(rng)), scaled(y0 + box_size(rng))}
        };
        const Points clipped{ClipperUtils::clip_clipper_polygon_with_subject_bbox(points, bbox)};
        if (clipped.size() == 1 || clipped.size() == 2)
            ++degenerate;
    }
    CHECK(degenerate == 0);
}

namespace {

// A plate with count - 1 parallel slots (the subject) minus count * (count - 1) posts that exactly
// fill the bars between the slot ends (the clip): the difference is a dense grid of small squares
// whose edges touch, as in the bottom surface of a slotted plate resting on posts. Upstream
// prusa3d/PrusaSlicer#12474 hangs on such grids ("Preparing infill 30%") in FixupFirstLefts1/2 of
// the bundled Clipper, called from JoinCommonEdges() while the PolyTree of the result is built.
struct DenseGrid
{
    Slic3r::Domain::Polygons subject;
    Slic3r::Domain::Polygons clip;
    double expected_area{0.};
};

DenseGrid dense_grid(const int count)
{
    using Slic3r::Domain::coord_t;
    constexpr coord_t pitch = 1500000;
    constexpr coord_t width = 500000;
    constexpr coord_t margin = 1000000;
    const coord_t extent = (count - 1) * pitch + width;
    const auto rectangle = [](coord_t x0, coord_t y0, coord_t x1, coord_t y1) {
        return Polygon{Point{x0, y0}, Point{x1, y0}, Point{x1, y1}, Point{x0, y1}};
    };
    DenseGrid out;
    out.subject.push_back(rectangle(-margin, -margin, extent + margin, extent + margin));
    for (int x = 0; x < count - 1; ++x) {
        Polygon slot = rectangle(x * pitch + width, 0, (x + 1) * pitch, extent);
        std::reverse(slot.points.begin(), slot.points.end());
        out.subject.push_back(std::move(slot));
    }
    for (int x = 0; x < count; ++x)
        for (int y = 0; y < count - 1; ++y)
            out.clip.push_back(rectangle(x * pitch, y * pitch + width, x * pitch + width, (y + 1) * pitch));
    out.expected_area = double(extent + 2 * margin) * double(extent + 2 * margin)
        - double(count - 1) * double(pitch - width) * double(extent)
        - double(count) * double(count - 1) * double(width) * double(pitch - width);
    return out;
}

} // namespace

TEST_CASE("Difference of a dense touching grid scales with the number of cells", "[algorithms][algorithms-clipper-utils][dense-grid]")
{
    // Going from 64 x 64 to 96 x 96 cells multiplies the output by 2.25. A near-linear kernel
    // takes about 2.5 times as long; the base commit takes about 7.7 times as long (quadratic
    // first-left fix-ups). The ratio does not depend on the speed of the machine.
    constexpr double max_time_ratio_96_to_64 = 4.;
    double seconds_at[2]{};
    for (const int count : {32, 64, 96}) {
        const DenseGrid grid = dense_grid(count);
        const auto start = std::chrono::steady_clock::now();
        const Slic3r::Domain::ExPolygons result = ClipperUtils::diff_ex(grid.subject, grid.clip);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        WARN("dense grid " << count << " x " << count << ": " << result.size() << " expolygons, " << seconds << " s");
        CHECK(Slic3r::Biz::Algorithms::ExPolygon::area(result) == Catch::Approx(grid.expected_area));
        if (count == 64)
            seconds_at[0] = seconds;
        else if (count == 96)
            seconds_at[1] = seconds;
    }
    CHECK(seconds_at[1] / seconds_at[0] < max_time_ratio_96_to_64);
}
