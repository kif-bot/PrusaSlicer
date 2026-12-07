/*================================================================*/
/*
 * File:    seq_slic3r_types.hpp
 *
 * Short names of the geometry types and functions used by the
 * sequential printing solver. They used to come from libslic3r
 * headers; libseqarrange now depends only on slic3r-domain and
 * slic3r-biz-algorithms, so that libslic3r can depend on it.
 */
/*================================================================*/

#ifndef slic3r_libseqarrange_seq_slic3r_types_hpp_
#define slic3r_libseqarrange_seq_slic3r_types_hpp_

#include "Slic3r/Domain/BoundingBox.hpp"
#include "Slic3r/Domain/Constants.hpp"
#include "Slic3r/Domain/Line.hpp"
#include "Slic3r/Domain/ExPolygon.hpp"
#include "Slic3r/Domain/Point.hpp"
#include "Slic3r/Domain/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/Geometry.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"

namespace Slic3r {

using coord_t = Slic3r::Domain::coord_t;
using Point = Slic3r::Domain::Point;
using Points = Slic3r::Domain::Points;
using Polygon = Slic3r::Domain::Polygon;
using Polygons = Slic3r::Domain::Polygons;
using ExPolygon = Slic3r::Domain::ExPolygon;
using ExPolygons = Slic3r::Domain::ExPolygons;
using Line = Slic3r::Domain::Line;
using Lines = Slic3r::Domain::Lines;
using Vec2d = Slic3r::Domain::Vec2d;
using Vector = Slic3r::Domain::Point;

using Slic3r::Domain::EPSILON;

using Slic3r::Biz::Algorithms::ClipperUtils::diff;
using Slic3r::Biz::Algorithms::ClipperUtils::offset;
using Slic3r::Biz::Algorithms::ClipperUtils::union_ex;
using Slic3r::Biz::Algorithms::Polygon::contains;
using Slic3r::Biz::Algorithms::Polygon::get_extents;

} // namespace Slic3r

namespace Slic3r::Geometry {

using Slic3r::Biz::Algorithms::Geometry::convex_hull;
using Slic3r::Biz::Algorithms::Geometry::segment_segment_intersection;

} // namespace Slic3r::Geometry

#endif /* slic3r_libseqarrange_seq_slic3r_types_hpp_ */
