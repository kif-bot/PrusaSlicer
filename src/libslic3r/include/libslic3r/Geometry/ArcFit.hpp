#pragma once

#include "Slic3r/Domain/Point.hpp"

#include <vector>

namespace Slic3r::Geometry {

/**
 * @brief A segment of a path fitted with lines and circular arcs.
 */
struct ArcFitSegment
{
    // The end point; the start point is the end of the previous segment (the first point of the
    // path for the first segment).
    Domain::Point end;
    // The radius of an arc in scaled units, 0 for a line.
    double radius{0.};
    // The direction of an arc.
    bool ccw{true};
    // The center of an arc in scaled units.
    Domain::Vec2d center{Domain::Vec2d::Zero()};
};

/**
 * @brief Fits a polyline with lines and circular arcs like the arc fitting of the G-code export
 * (ArcWelder, with its default tolerance of the arc length).
 *
 * @param points The polyline, scaled.
 * @param tolerance The largest distance of the result from the points, scaled, > 0.
 * @return The segments after the first point; empty for fewer than two points.
 */
std::vector<ArcFitSegment> fit_arcs(const Domain::Points& points, double tolerance);

} // namespace Slic3r::Geometry
