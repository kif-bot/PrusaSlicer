#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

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
    // The wrappers for several polygons drop empty results, so nothing of the polygon is left.
    CHECK(ClipperUtils::clip_clipper_polygons_with_subject_bbox(Slic3r::Domain::Polygons{polygon}, bbox).empty());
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
