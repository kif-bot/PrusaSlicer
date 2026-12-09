#include "libslic3r/Geometry/ArcFit.hpp"

#include "libslic3r/Geometry/ArcWelder.hpp"

#include <cmath>

namespace Slic3r::Geometry {

std::vector<ArcFitSegment> fit_arcs(const Domain::Points& points, const double tolerance)
{
    std::vector<ArcFitSegment> segments;
    if (points.size() < 2) {
        return segments;
    }
    const ArcWelder::Path path{
        ArcWelder::fit_path(points, tolerance, ArcWelder::default_arc_length_percent_tolerance)
    };
    segments.reserve(path.size());
    for (size_t i = 1; i < path.size(); ++i) {
        const ArcWelder::Segment& segment{path[i]};
        ArcFitSegment out{.end = segment.point};
        if (!segment.linear()) {
            out.radius = std::abs(double(segment.radius));
            out.ccw    = segment.ccw();
            out.center = ArcWelder::arc_center(
                path[i - 1].point.cast<double>(),
                segment.point.cast<double>(),
                double(segment.radius),
                segment.ccw()
            );
        }
        segments.push_back(out);
    }
    return segments;
}

} // namespace Slic3r::Geometry
