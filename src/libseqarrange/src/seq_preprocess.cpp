/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_preprocess.hpp
 *
 * Object preprocessing for the sequential printing SMT model.
 */
/*================================================================*/

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>

#include "seq_defs.hpp"

#include "Slic3r/Biz/Algorithms/DouglasPeucker.hpp"
#include "seq_slic3r_types.hpp"
#include "Slic3r/Biz/Algorithms/Point.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"

#include "seq_preprocess.hpp"
#include "libseqarrange/seq_interface.hpp"


/*----------------------------------------------------------------*/

using namespace std;
using namespace Slic3r;
using namespace Slic3r::Biz;
//using namespace ClipperLib;


/*----------------------------------------------------------------*/

namespace Sequential
{

        

/*----------------------------------------------------------------*/

// These are only approximate values for M3S, TODO: measure MK3S for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S =
{
    {
        {-500000, -500000},
        {500000, -500000},
        {500000, 500000},
        {-500000, 500000}
    }
};


// TODO: measure MK3S for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S =
{
    {
        {-2000000, -10000000},
        {2000000, -10000000},
        {2000000, 2000000},
        {-2000000, 2000000}
    }	
};


// TODO: measure MK3S for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S =
{
    {
        {-1000000, 500000},
        {1000000, 500000},
        {1000000, -250000000},
        {-1000000, -250000000}	
    }
};


// TODO: measure MK3S for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S =
{
    {
        {-250000000, 2000000},
        {250000000, 2000000},	
        {250000000, 2100000},
        {-250000000, 2100000}
    }
};

    
// TODO: measure MK3S for true values
const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_ALL_LEVELS_MK3S =
{
    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S,
    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S,
    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S,
    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S    
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S =
{
    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S,
    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S =
{
    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S,
    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S    
};


/*----------------------------------------------------------------*/

// Nozzle height range: 0.00mm-4.9mm
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK4 =
{
    {
	/* hand tailored */
	{ -5000000,  -5000000},
	{ 5000000,  -5000000},
	{ 5000000,  5000000},
	{ -5000000,  5000000}
	
	/* original from decimator
	{ -3 728 158,  -1 611 789},
	{ -468 223,  -4 034 578},
	{ 2 543 938,  -2 732 339},
	{ 3 259 933,  -2 422 789},
	{ 3 728 160,  1 611 785},
	{ 468 227,  4 034 579},
	{ -1 666 062,  3 111 867},
	{ -3 259 931,  2 422 789},
	*/
    }
};

// Extruder height range: 4.9mm-13.0mm
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK4 =
{
    {   /* fan - hand tailored */
	{ -10000000, -21000000},	
	{ 37000000, -21000000},
	{ 37000000,  44000000},
	{ -10000000,  44000000}

	/* fan - original from decimator
	{  87952801,    3665480},	
	{ 103166346,   -1375028},	
	{ 105384145,   -1136906},	
	{ 107137556,     241781},	
	{ 107889619,    2905295},		
	{ 102396166,   55454515},	
	{ 101386126,   58737097},	
	{  93 053 422,   62777197},	
	{  87 447 788,   59999636},	
	{  70 782 970,   28440457},	

	// nozzle
	{ -29 076 068,  18 872 356},	
	{ -29 001 876,  18 872 356},	
	{ -29 001 876,  18 952 646},	
	{ -29076068,  18952646},	

 */
    },
    {   /* body - hand tailored */
	{-40000000, -45000000},
	{ 38000000, -45000000},
	{ 38000000,  20000000},
	{-40000000,  20000000}
	
        /* body - original from decimator
	{ -68105202,  -14269412},	
	{ -62019977,  -20740757},	
	{ -37145411,  -25968391},	
	{ -23949432,  -25968391},	
	{    919905,  -20740757},	
	{   3102334,  -16781961},	
	{   8275483,    3033496},	
	{   -130845,   26409612},	
	{ -20142759,   38793397},	
	{ -62268386,   38793397},	
	{ -67090122,   17070789},	

	// nozzle
	{ -29076068,  18872356},	
	{ -29001876,  18872356},	
	{ -29001876,  18952646},	
	{ -29076068,  18952646},	
	*/
    }
};


// Gantry height range: 13.0mm-15.0mm
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK4 =
{
    {
	/* hand tailored */
	{ -350000000, -4000000},
        { 350000000, -4000000},
        { 350000000, -14000000},
        { -350000000, -14000000}

	/* original from decimator
        { -206972968,  -12664471},
        { -206470468,  -13167301}
        { 164374531,  -13167301},
        { 164877031,  -12664471},
        { 164877031,  -5630724},
        { 164374531,  -5128674},
        { -206470468,  -5128674},
        { -206972968,  -5630724},

	nozzle
        { -29111351,  18877954},
        { -29022835,  18841825},
        { -28966594,  18940523},
        { -29040014,  18983178},
        */
    }
};

    
// Hose height range: 15.0mm-infinity (the hose is the last)
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK4 =
{
    {
	/* rigid hose - hand tailored */
	{ -12000000, -350000000},
	{   9000000, -350000000},
	{   9000000,  -39000000},
	{ -12000000,  -39000000}
	
	/* original from decimator
	{ -40942228,  -22802359},
        { -38008017,  -64681679},
        { -23603700,  -65215173},
        { -20135995,  -20401563},
        { -28933517,  21680323},

	// nozzle
        { -29111351,  18877954},
        { -29022835,  18841825},
        { -28966594,  18940523},
        { -29040014,  18983178},
	*/
    },
    {
	/* flexible hose - hand tailored */
	{ -12000000, -350000000},
	{ 250000000, -350000000},
	{ 250000000,  -82000000},
	{ -12000000,  -82000000}
    }
};
    

const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_ALL_LEVELS_MK4 =
{
    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK4,
    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK4,
    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK4,
    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK4    
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK4 =
{
    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK4,
    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK4
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK4 =
{
    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK4,
    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK4    
};
    

/*----------------------------------------------------------------*/

// TODO: Measure XL for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_XL =
{
    {
        {-500000, -500000},
        {500000, -500000},
        {500000, 500000},
        {-500000, 500000}
    }
};


// TODO: Measure XL for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_XL =
{
    {
        {-2000000, -10000000},
        {2000000, -10000000},
        {2000000, 2000000},
        {-2000000, 2000000}
    }	
};


// TODO: Measure XL for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_XL =
{
    {
        {-1000000, 500000},
        {1000000, 500000},
        {1000000, -250000000},
        {-1000000, -250000000}	
    }
};


// TODO: Measure XL for true values
const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_XL =
{
    {
        {-250000000, 2000000},
        {250000000, 2000000},	
        {250000000, 2100000},
        {-250000000, 2100000}
    }
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_ALL_LEVELS_XL =
{
    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_XL,
    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_XL,
    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_XL,
    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_XL    
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_XL =
{
    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_XL,
    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_XL
};


const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_XL =
{
    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_XL,
    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_XL    
};
    
    
/*----------------------------------------------------------------*/

Rational scaleDown_CoordinateForSequentialSolver(int64_t x)
{
    return Rational(x, SEQ_SLICER_SCALE_FACTOR);
}


void scaleDown_PolygonForSequentialSolver(const Slic3r::Polygon &polygon,
					  Slic3r::Polygon       &scale_down_polygon)
{
    scaleDown_PolygonForSequentialSolver(SEQ_SLICER_SCALE_FACTOR, polygon, scale_down_polygon);
}


void scaleDown_PolygonForSequentialSolver(coord_t                scale_factor,
					  const Slic3r::Polygon &polygon,
					  Slic3r::Polygon       &scale_down_polygon)
{
    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	scale_down_polygon.points.insert(scale_down_polygon.points.begin() + i, Point(polygon.points[i].x() / scale_factor, polygon.points[i].y() / scale_factor));
    }
    Algorithms::Polygon::make_counter_clockwise(scale_down_polygon);
}


Slic3r::Polygon scaleDown_PolygonForSequentialSolver(coord_t scale_factor, const Slic3r::Polygon &polygon)
{
    Slic3r::Polygon scale_down_polygon;
	
    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	scale_down_polygon.points.insert(scale_down_polygon.points.begin() + i, Point(polygon.points[i].x() / scale_factor, polygon.points[i].y() / scale_factor));
    }
    Algorithms::Polygon::make_counter_clockwise(scale_down_polygon);

    return scale_down_polygon;
}


// The largest step of the solver grid not above x, and the smallest not below it.
static coord_t floor_StepForSequentialSolver(coord_t x)
{
    const coord_t step = x / SEQ_SLICER_SCALE_FACTOR;
    return (x % SEQ_SLICER_SCALE_FACTOR != 0 && x < 0) ? step - 1 : step;
}

static coord_t ceil_StepForSequentialSolver(coord_t x)
{
    const coord_t step = x / SEQ_SLICER_SCALE_FACTOR;
    return (x % SEQ_SLICER_SCALE_FACTOR != 0 && x > 0) ? step + 1 : step;
}


// The bounding box of the points.
static BoundingBox get_PointsExtents(const Slic3r::Points& points)
{
    BoundingBox box;
    box.min = box.max = points.front();
    for (const Point& point : points) {
        box.min = Point(std::min(box.min.x(), point.x()), std::min(box.min.y(), point.y()));
        box.max = Point(std::max(box.max.x(), point.x()), std::max(box.max.y(), point.y()));
    }
    box.defined = true;
    return box;
}

Slic3r::Polygon convert_PointsForSequentialSolver(const Slic3r::Points& points)
{
    if (points.empty()) {
        return {};
    }
    Slic3r::Points truncated_points;
    truncated_points.reserve(points.size());
    for (const Point& point : points) {
        truncated_points
            .emplace_back(point.x() / SEQ_SLICER_SCALE_FACTOR, point.y() / SEQ_SLICER_SCALE_FACTOR);
    }
    Slic3r::Polygon hull = Algorithms::Geometry::convex_hull(truncated_points);
    Algorithms::Polygon::make_counter_clockwise(hull);

    bool contains = hull.points.size() >= 3;
    for (size_t i = 0; contains && i < truncated_points.size(); ++i) {
        contains = Algorithms::Polygon::contains(hull, truncated_points[i], true);
    }
    if (contains) {
        return hull;
    }
    // A point or a line on the grid, which the solver would skip: the hull of the grid cells of
    // the points (a cell at least one step wide), which contains them before and after the
    // truncation (toward zero); along a slanted line, a strip of one or two steps.
    Slic3r::Points corners;
    corners.reserve(4 * points.size());
    for (const Point& point : points) {
        const coord_t min_x = floor_StepForSequentialSolver(point.x());
        const coord_t min_y = floor_StepForSequentialSolver(point.y());
        const coord_t max_x = std::max(ceil_StepForSequentialSolver(point.x()), min_x + 1);
        const coord_t max_y = std::max(ceil_StepForSequentialSolver(point.y()), min_y + 1);
        corners.insert(
            corners.end(),
            {{min_x, min_y}, {max_x, min_y}, {max_x, max_y}, {min_x, max_y}}
        );
    }
    Slic3r::Polygon cells = Algorithms::Geometry::convex_hull(corners);
    Algorithms::Polygon::make_counter_clockwise(cells);

    return cells;
}

// The conversion of nested point sets, the outermost first: the conversion of each set together
// with the sets inside it and the conversion of those (exact on the grid), so that it contains the
// conversion of the inner sets also where that is the hull of grid cells.
static Slic3r::Polygon
convert_NestedPointsForSequentialSolver(const std::vector<Slic3r::Points>& point_sets)
{
    Slic3r::Polygon converted;
    Slic3r::Points points;
    for (auto point_set = point_sets.rbegin(); point_set != point_sets.rend(); ++point_set) {
        if (point_set->empty()) {
            continue;
        }
        points.insert(points.end(), point_set->begin(), point_set->end());
        Slic3r::Points nested_points = points;
        for (const Point& point : converted.points) {
            nested_points.emplace_back(
                point.x() * SEQ_SLICER_SCALE_FACTOR,
                point.y() * SEQ_SLICER_SCALE_FACTOR
            );
        }
        converted = convert_PointsForSequentialSolver(nested_points);
    }
    return converted;
}

void scaleUp_PositionForSlicer(
    const Rational& position_X,
    const Rational& position_Y,
    coord_t& scaled_position_X,
    coord_t& scaled_position_Y
)
{
    scaleUp_PositionForSlicer(
        SEQ_SLICER_SCALE_FACTOR,
        position_X,
        position_Y,
        scaled_position_X,
        scaled_position_Y
    );
}

void scaleUp_PositionForSlicer(coord_t        scale_factor,
			       const Rational &position_X,
			       const Rational &position_Y,			       
			       coord_t        &scaled_position_X,
			       coord_t        &scaled_position_Y)
{
    scaled_position_X = (position_X.normalize() * scale_factor).as_int64();
    scaled_position_Y = (position_Y.normalize() * scale_factor).as_int64();
}


void scaleUp_PositionForSlicer(
    const Rational& position_X,
    const Rational& position_Y,
    int64_t& scaled_position_X,
    int64_t& scaled_position_Y
)
{
    scaled_position_X = (position_X.normalize() * SEQ_SLICER_SCALE_FACTOR).as_int64();
    scaled_position_Y = (position_Y.normalize() * SEQ_SLICER_SCALE_FACTOR).as_int64();
}



void scaleUp_PositionForSlicer(double position_X, double position_Y, coord_t &scaled_position_X, coord_t &scaled_position_Y)
{
    scaleUp_PositionForSlicer(SEQ_SLICER_SCALE_FACTOR, position_X, position_Y, scaled_position_X, scaled_position_Y);
}


void scaleUp_PositionForSlicer(coord_t  scale_factor,
			       double   position_X,
			       double   position_Y,
			       coord_t &scaled_position_X,
			       coord_t &scaled_position_Y)
{
    scaled_position_X = scale_factor * position_X;
    scaled_position_Y = scale_factor * position_Y;    
}


Slic3r::Polygon scaleUp_PolygonForSlicer(const Slic3r::Polygon &polygon)
{
    return scaleUp_PolygonForSlicer(SEQ_SLICER_SCALE_FACTOR, polygon);
}


Slic3r::Polygon scaleUp_PolygonForSlicer(coord_t scale_factor, const Slic3r::Polygon &polygon)
{
    Slic3r::Polygon poly = polygon;

    for (unsigned int i = 0; i < poly.points.size(); ++i)
    {
	poly.points[i] = Slic3r::Point(poly.points[i].x() * scale_factor, poly.points[i].y() * scale_factor);
    }

    return poly;
}


Slic3r::Polygon scaleUp_PolygonForSlicer(const Polygon &polygon, double x_pos, double y_pos)
{
    return scaleUp_PolygonForSlicer(SEQ_SLICER_SCALE_FACTOR, polygon, x_pos, y_pos);
}

Slic3r::Polygon scaleUp_PolygonForSlicer(coord_t scale_factor, const Polygon &polygon, double x_pos, double y_pos)
{
    Slic3r::Polygon poly = polygon;

    for (unsigned int i = 0; i < poly.points.size(); ++i)
    {
        using Slic3r::Biz::Algorithms::Point::round;
        poly.points[i] = Point(round(Vec2d{
            poly.points[i].x() * scale_factor + x_pos * scale_factor,
            poly.points[i].y() * scale_factor + y_pos * scale_factor
        }).cast<coord_t>());
    }

    return poly;
}


Slic3r::Polygon truncate_PolygonAsSeenBySequentialSolver(coord_t scale_factor, const Slic3r::Polygon &polygon)
{
    Slic3r::Polygon scale_down_polygon = scaleDown_PolygonForSequentialSolver(scale_factor, polygon);
    Slic3r::Polygon scale_up_polygon = scaleUp_PolygonForSlicer(scale_factor, scale_down_polygon);

    return scale_up_polygon;
}


void ground_PolygonByBoundingBox(Slic3r::Polygon &polygon)
{    
    BoundingBox polygon_box = get_extents(polygon);

    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	polygon.points[i] -= polygon_box.min;
    }    
}


void ground_PolygonByFirstPoint(Slic3r::Polygon &polygon)
{
    Point first = polygon.points[0];
    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	polygon.points[i] -= first;
    }    
}


void shift_Polygon(Slic3r::Polygon &polygon, coord_t x_offset, coord_t y_offset)
{
    Point offset(x_offset, y_offset);
    
    shift_Polygon(polygon, offset);
}


void shift_Polygon(Slic3r::Polygon &polygon, const Slic3r::Point &offset)
{
    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	polygon.points[i] += offset;
    }           
}


/*----------------------------------------------------------------*/

Polygon transform_UpsideDown(const SolverConfiguration &solver_configuration, const Polygon &polygon)
{
    return transform_UpsideDown(solver_configuration, SEQ_SLICER_SCALE_FACTOR, polygon);
}


Polygon transform_UpsideDown(const SolverConfiguration &solver_configuration, coord_t scale_factor, const Polygon &polygon)
{
    Polygon poly = polygon;

    for (unsigned int i = 0; i < poly.points.size(); ++i)
    {	
	poly.points[i] = Point(poly.points[i].x(),
			       (coord_t)((solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y())  * scale_factor - poly.points[i].y()));
    }

    return poly;    
}


void transform_UpsideDown(const SolverConfiguration &solver_configuration, const coord_t &scaled_x_pos, const coord_t &scaled_y_pos, coord_t &transformed_x_pos, coord_t &transformed_y_pos)
{
    transform_UpsideDown(solver_configuration, SEQ_SLICER_SCALE_FACTOR, scaled_x_pos, scaled_y_pos, transformed_x_pos, transformed_y_pos);
}


void transform_UpsideDown(const SolverConfiguration &solver_configuration, coord_t scale_factor, const coord_t &scaled_x_pos, const coord_t &scaled_y_pos, coord_t &transformed_x_pos, coord_t &transformed_y_pos)
{
    transformed_x_pos = scaled_x_pos;
    transformed_y_pos = (solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y()) * scale_factor - scaled_y_pos;
}


/*----------------------------------------------------------------*/

void grow_PolygonForContainedness(coord_t center_x, coord_t center_y, Slic3r::Polygon &polygon)
{
    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	polygon.points[i] *= SEQ_POLYGON_DECIMATION_GROW_FACTOR;
    }
    
    BoundingBox polygon_box = get_extents(polygon);
    
    coord_t shift_x = ((polygon_box.min.x() + polygon_box.max.x()) / 2) - center_x;
    coord_t shift_y = ((polygon_box.min.y() + polygon_box.max.y()) / 2) - center_y;
    
    for (unsigned int i = 0; i < polygon.points.size(); ++i)
    {
	polygon.points[i] -= Point(shift_x, shift_y);
    }    
}


coord_t calc_PolygonDecimationMaxExtension(const BoundingBox& original_box)
{
    const int64_t size = std::max(
        int64_t{original_box.max.x()} - original_box.min.x(),
        int64_t{original_box.max.y()} - original_box.min.y()
    );
    const int64_t extension = int64_t(SEQ_POLYGON_DECIMATION_MAX_RELATIVE_EXTENSION * double(size));
    return coord_t(
        std::clamp<int64_t>(
            extension,
            SEQ_POLYGON_DECIMATION_MAX_EXTENSION,
            SEQ_POLYGON_DECIMATION_MAX_COORDINATE
        )
    );
}


bool can_grow_PolygonForContainedness(
    coord_t center_x,
    coord_t center_y,
    const BoundingBox& original_box,
    const Slic3r::Polygon& polygon
)
{
    // The same steps as grow_PolygonForContainedness(), in double and 64-bit integers.
    const double max_coordinate = SEQ_POLYGON_DECIMATION_MAX_COORDINATE;
    const int64_t extension     = calc_PolygonDecimationMaxExtension(original_box);
    const int64_t bound         = SEQ_POLYGON_DECIMATION_MAX_COORDINATE;
    const int64_t limit_min_x   = std::max(original_box.min.x() - extension, -bound);
    const int64_t limit_min_y   = std::max(original_box.min.y() - extension, -bound);
    const int64_t limit_max_x   = std::min(original_box.max.x() + extension, bound);
    const int64_t limit_max_y   = std::min(original_box.max.y() + extension, bound);
    int64_t min_x               = std::numeric_limits<int64_t>::max();
    int64_t min_y               = std::numeric_limits<int64_t>::max();
    int64_t max_x               = std::numeric_limits<int64_t>::min();
    int64_t max_y               = std::numeric_limits<int64_t>::min();

    for (const Point& point : polygon.points) {
        const double x = point.x() * SEQ_POLYGON_DECIMATION_GROW_FACTOR;
        const double y = point.y() * SEQ_POLYGON_DECIMATION_GROW_FACTOR;
        if (std::abs(x) > max_coordinate || std::abs(y) > max_coordinate) {
            return false;
        }
        min_x = std::min(min_x, static_cast<int64_t>(x));
        min_y = std::min(min_y, static_cast<int64_t>(y));
        max_x = std::max(max_x, static_cast<int64_t>(x));
        max_y = std::max(max_y, static_cast<int64_t>(y));
    }
    if (polygon.points.empty()) {
        return true;
    }
    const int64_t shift_x = (min_x + max_x) / 2 - center_x;
    const int64_t shift_y = (min_y + max_y) / 2 - center_y;

    return min_x - shift_x >= limit_min_x
        && max_x - shift_x <= limit_max_x
        && min_y - shift_y >= limit_min_y
        && max_y - shift_y <= limit_max_y;
}


bool check_PolygonUnreachableZoneRange(
    const Slic3r::Polygon& polygon,
    const std::vector<Slic3r::Polygon>& extruder_polygons
)
{
    const auto max_coordinate = [](const Slic3r::Polygon& polygon)
    {
        int64_t max = 0;
        for (const Point& point : polygon.points) {
            max = std::max({max, std::abs(int64_t{point.x()}), std::abs(int64_t{point.y()})});
        }
        return max;
    };
    const int64_t polygon_max = max_coordinate(polygon);
    for (const Slic3r::Polygon& extruder_polygon : extruder_polygons) {
        if (polygon_max + max_coordinate(extruder_polygon) > SEQ_CLIPPER_MAX_COORDINATE) {
            return false;
        }
    }
    return true;
}

ObjectShift calc_ObjectCenterShift(const ObjectToPrint& object_to_print)
{
    int64_t min_x = std::numeric_limits<int64_t>::max();
    int64_t min_y = std::numeric_limits<int64_t>::max();
    int64_t max_x = std::numeric_limits<int64_t>::min();
    int64_t max_y = std::numeric_limits<int64_t>::min();
    for (const auto& [height, polygon] : object_to_print.pgns_at_height) {
        for (const Point& point : polygon.points) {
            min_x = std::min<int64_t>(min_x, point.x());
            min_y = std::min<int64_t>(min_y, point.y());
            max_x = std::max<int64_t>(max_x, point.x());
            max_y = std::max<int64_t>(max_y, point.y());
        }
    }
    if (min_x > max_x) {
        return ObjectShift{};
    }
    // In 64 bits: the rounded center of an object close to an end of the range of coord_t can
    // leave it (2147.46 mm rounds to 2147.5 mm).
    const auto round_to_step = [](const int64_t value)
    {
        const int64_t half  = SEQ_SLICER_SCALE_FACTOR / 2;
        const int64_t steps = value >= 0 ?
            (value + half) / SEQ_SLICER_SCALE_FACTOR :
            -((half - value) / SEQ_SLICER_SCALE_FACTOR);
        return steps * SEQ_SLICER_SCALE_FACTOR;
    };
    return ObjectShift{round_to_step((min_x + max_x) / 2), round_to_step((min_y + max_y) / 2)};
}

ObjectToPrint shift_ObjectToPrint(const ObjectToPrint& object_to_print, const ObjectShift& shift)
{
    // A plain translation by whole steps of the solver, so that the solver prepares the moved
    // object exactly as that translated mesh (the decimation, its growth and the truncation toward
    // zero depend on where the polygon is). Subtracted in 64 bits and checked before the vertex is
    // stored back as coord_t.
    const auto shift_coordinate = [&](const coord_t coordinate, const int64_t by)
    {
        const int64_t shifted = int64_t{coordinate} - by;
        if (shifted < std::numeric_limits<coord_t>::min()
            || shifted > std::numeric_limits<coord_t>::max())
        {
            throw ObjectOutOfRangeException(object_to_print.id);
        }
        return coord_t(shifted);
    };
    ObjectToPrint shifted = object_to_print;
    for (auto& [height, polygon] : shifted.pgns_at_height) {
        for (Point& point : polygon.points) {
            point =
                Point(shift_coordinate(point.x(), shift.x), shift_coordinate(point.y(), shift.y));
        }
    }
    return shifted;
}

// Whether the polygons of the arrangement (with extra safety) of the object can leave the range of
// its unreachable zones while those of the check are within it. Both lie within the bounding box of
// the given polygon of a level grown by the extension of the decimation (the envelope of the check
// reaches less far) and by 2 steps of the solver; twice the extension is kept for a margin.
static bool is_ObjectNearUnreachableZoneRange(
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object_to_print
)
{
    for (const auto& [height, polygon] : object_to_print.pgns_at_height) {
        const auto slice = printer_geometry.extruder_slices.find(height);
        if (polygon.points.empty() || slice == printer_geometry.extruder_slices.end()) {
            continue;
        }
        const BoundingBox box = get_extents(polygon);
        const int64_t reach =
            std::max(
                {-int64_t{box.min.x()},
                 -int64_t{box.min.y()},
                 int64_t{box.max.x()},
                 int64_t{box.max.y()}}
            )
            + 2 * int64_t{calc_PolygonDecimationMaxExtension(box)}
            + 2 * SEQ_SLICER_SCALE_FACTOR;
        for (const Slic3r::Polygon& extruder_polygon : slice->second) {
            for (const Point& point : extruder_polygon.points) {
                if (reach + std::max(std::abs(int64_t{point.x()}), std::abs(int64_t{point.y()}))
                    > SEQ_CLIPPER_MAX_COORDINATE)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

// The shift with which the arrangement gives the object to the solver, or nothing when it does not
// (too large for the arrangement, or out of the range about its center too): then it places the
// object alone, prepared as the check prepares it.
static std::optional<ObjectShift> calc_ArrangementShift(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object_to_print
)
{
    std::vector<Slic3r::Polygon> convex_level_polygons;
    std::vector<Slic3r::Polygon> box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_box_level_polygons;
    try {
        return prepare_ExtruderPolygonsAboutCenter(
            solver_configuration,
            printer_geometry,
            object_to_print,
            convex_level_polygons,
            box_level_polygons,
            extruder_convex_level_polygons,
            extruder_box_level_polygons,
            true
        );
    } catch (const ObjectTooLargeException&) {
        return std::nullopt;
    }
}

ObjectShift prepare_ExtruderPolygonsAboutCenter(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object_to_print,
    std::vector<Slic3r::Polygon>& convex_level_polygons,
    std::vector<Slic3r::Polygon>& box_level_polygons,
    std::vector<std::vector<Slic3r::Polygon>>& convex_level_references,
    std::vector<std::vector<Slic3r::Polygon>>& box_level_references,
    std::vector<std::vector<Slic3r::Polygon>>& extruder_convex_level_polygons,
    std::vector<std::vector<Slic3r::Polygon>>& extruder_box_level_polygons,
    bool extra_safety
)
{
    if (!extra_safety && is_ObjectNearUnreachableZoneRange(printer_geometry, object_to_print)) {
        // The polygons of the arrangement are larger: close to the range, the arrangement can move
        // an object about its center that the check could take where it is. The check then moves it
        // by the same shift, so that it checks the object as the arrangement solved it (the
        // truncation to the grid of the solver depends on where the polygons are). The polygons of
        // the check, within those of the arrangement, stay within the range there.
        const std::optional<ObjectShift> shift =
            calc_ArrangementShift(solver_configuration, printer_geometry, object_to_print);
        if (shift.has_value() && *shift != ObjectShift{}) {
            prepare_ExtruderPolygons(
                solver_configuration,
                printer_geometry,
                shift_ObjectToPrint(object_to_print, *shift),
                convex_level_polygons,
                box_level_polygons,
                convex_level_references,
                box_level_references,
                extruder_convex_level_polygons,
                extruder_box_level_polygons,
                false
            );
            return *shift;
        }
    }

    const std::size_t convex_count = convex_level_polygons.size();
    const std::size_t box_count    = box_level_polygons.size();
    try {
        prepare_ExtruderPolygons(
            solver_configuration,
            printer_geometry,
            object_to_print,
            convex_level_polygons,
            box_level_polygons,
            convex_level_references,
            box_level_references,
            extruder_convex_level_polygons,
            extruder_box_level_polygons,
            extra_safety
        );
        return ObjectShift{};
    } catch (const ObjectOutOfRangeException&) {
        // Only an object rejected where it is gets moved; the levels it prepared are dropped.
        convex_level_polygons.resize(convex_count);
        box_level_polygons.resize(box_count);
        convex_level_references.resize(convex_count);
        box_level_references.resize(box_count);
        extruder_convex_level_polygons.resize(convex_count);
        extruder_box_level_polygons.resize(box_count);
    }
    const ObjectShift shift = calc_ObjectCenterShift(object_to_print);
    prepare_ExtruderPolygons(
        solver_configuration,
        printer_geometry,
        shift_ObjectToPrint(object_to_print, shift),
        convex_level_polygons,
        box_level_polygons,
        convex_level_references,
        box_level_references,
        extruder_convex_level_polygons,
        extruder_box_level_polygons,
        extra_safety
    );
    return shift;
}

ObjectShift prepare_ExtruderPolygonsAboutCenter(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object_to_print,
    std::vector<Slic3r::Polygon>& convex_level_polygons,
    std::vector<Slic3r::Polygon>& box_level_polygons,
    std::vector<std::vector<Slic3r::Polygon>>& extruder_convex_level_polygons,
    std::vector<std::vector<Slic3r::Polygon>>& extruder_box_level_polygons,
    bool extra_safety
)
{
    std::vector<std::vector<Slic3r::Polygon>> convex_level_references(convex_level_polygons.size());
    std::vector<std::vector<Slic3r::Polygon>> box_level_references(box_level_polygons.size());
    return prepare_ExtruderPolygonsAboutCenter(
        solver_configuration,
        printer_geometry,
        object_to_print,
        convex_level_polygons,
        box_level_polygons,
        convex_level_references,
        box_level_references,
        extruder_convex_level_polygons,
        extruder_box_level_polygons,
        extra_safety
    );
}

// Whether polygon contains all points of original_polygon.
static bool
contains_PolygonPoints(const Slic3r::Polygon& polygon, const Slic3r::Polygon& original_polygon)
{
    for (unsigned int i = 0; i < original_polygon.points.size(); ++i) {
        if (!Algorithms::Polygon::contains(polygon, original_polygon.points[i])) {
            return false;
        }
    }
    return true;
}


void decimate_PolygonForSequentialSolver(const SolverConfiguration &solver_configuration,
					 const Slic3r::Polygon     &polygon,
					 Slic3r::Polygon           &decimated_polygon,
					 bool                       extra_safety)
{
    double DP_tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(solver_configuration.decimation_precision);

    decimate_PolygonForSequentialSolver(DP_tolerance, polygon, decimated_polygon, extra_safety);
}

    
// The convex hull of the points; their bounding rectangle where the hull degenerates, so that the
// extreme points stay for the checks of the range.
static Slic3r::Polygon calc_PolygonHullOrBox(const Slic3r::Points& points)
{
    Slic3r::Polygon hull = Algorithms::Geometry::convex_hull(points);
    if (hull.points.size() < 3 && !points.empty()) {
        const BoundingBox box = get_PointsExtents(points);
        hull                  = Slic3r::Polygon(
            {box.min, {box.max.x(), box.min.y()}, box.max, {box.min.x(), box.max.y()}}
        );
    }
    Algorithms::Polygon::make_counter_clockwise(hull);
    return hull;
}

// The decimation of the source polygon, grown until it contains the polygon, which contains the
// source polygon. The growth is about the center of the source polygon and within its bounds, as
// for the source polygon alone; where it cannot contain the polygon, the hull of the polygon.
static void decimate_PolygonForContainedness(
    double DP_tolerance,
    const Slic3r::Polygon& source_polygon,
    const Slic3r::Polygon& polygon,
    Slic3r::Polygon& decimated_polygon,
    bool extra_safety
)
{
    decimated_polygon = source_polygon;
    Algorithms::Polygon::make_counter_clockwise(decimated_polygon);

    Algorithms::DouglasPeucker::douglas_peucker(decimated_polygon, DP_tolerance);

    const BoundingBox target_box = get_extents(polygon);
    BoundingBox polygon_box      = get_extents(source_polygon);

    coord_t center_x = coord_t((int64_t{polygon_box.min.x()} + polygon_box.max.x()) / 2);
    coord_t center_y = coord_t((int64_t{polygon_box.min.y()} + polygon_box.max.y()) / 2);

    if (std::max(
            {-int64_t{target_box.min.x()},
             -int64_t{target_box.min.y()},
             int64_t{target_box.max.x()},
             int64_t{target_box.max.y()}}
        )
        > SEQ_POLYGON_DECIMATION_MAX_COORDINATE)
    {
        // Out of the range of the growth; the unreachable zones reject such a polygon.
        decimated_polygon = calc_PolygonHullOrBox(polygon.points);
    } else if (decimated_polygon.points.size() >= 4) {
        // The growth is about the center of the bounding box of the original polygon. When that
        // center lies on or close to an edge that the decimation kept, the edge stays on or near
        // its line and a dropped vertex beyond it is not covered, so the growth is bounded, in
        // steps, by the bounding box of the original polygon and by the range of the coordinates,
        // and falls back to the convex hull of the original polygon, which contains it.
        bool contains = false;
        for (int growth = 0; growth < SEQ_POLYGON_DECIMATION_MAX_GROWTHS && !contains; ++growth) {
            if (!can_grow_PolygonForContainedness(
                    center_x,
                    center_y,
                    polygon_box,
                    decimated_polygon
                ))
            {
                break;
            }
            grow_PolygonForContainedness(center_x, center_y, decimated_polygon);
            contains = contains_PolygonPoints(decimated_polygon, polygon);
        }
        if (!contains) {
            decimated_polygon = calc_PolygonHullOrBox(polygon.points);
        }

        if (extra_safety) {
            Slic3r::Polygon prefinal_polygon = decimated_polygon;

            for (int growth = 0; growth < SEQ_POLYGON_DECIMATION_MAX_GROWTHS; ++growth) {
                if (!can_grow_PolygonForContainedness(
                        center_x,
                        center_y,
                        polygon_box,
                        decimated_polygon
                    ))
                {
                    break;
                }
                grow_PolygonForContainedness(center_x, center_y, decimated_polygon);
                Slic3r::Polygon truncated_polygon = truncate_PolygonAsSeenBySequentialSolver(
                    SEQ_SLICER_SCALE_FACTOR,
                    decimated_polygon
                );

                bool trunc_contains = true;
                for (unsigned int i = 0; i < prefinal_polygon.points.size(); ++i) {
                    if (!Slic3r::Biz::Algorithms::Polygon::
                            contains(truncated_polygon, prefinal_polygon.points[i], false))
                    {
                        trunc_contains = false;
                        break;
                    }
                }

                if (trunc_contains) {
                    return;
                }
            }
            // The bounding rectangle grown by two steps of the solver contains the polygon strictly
            // also as the solver truncates it (toward zero, by less than one step); the polygon is
            // within SEQ_POLYGON_DECIMATION_MAX_COORDINATE, so its coordinates are representable.
            BoundingBox prefinal_box = get_extents(prefinal_polygon);
            const coord_t margin     = 2 * SEQ_SLICER_SCALE_FACTOR;

            decimated_polygon = {
                {prefinal_box.min.x() - margin, prefinal_box.min.y() - margin},
                {prefinal_box.max.x() + margin, prefinal_box.min.y() - margin},
                {prefinal_box.max.x() + margin, prefinal_box.max.y() + margin},
                {prefinal_box.min.x() - margin, prefinal_box.max.y() + margin}
            };
        }
    }
    else
    {
	decimated_polygon = { { target_box.min.x(), target_box.min.y() },
			      { target_box.max.x(), target_box.min.y() },
			      { target_box.max.x(), target_box.max.y() },
			      { target_box.min.x(), target_box.max.y() } };
    }
    
    #ifdef SEQ_DEBUG
    {
	printf("Comparison: %ld, %ld\n", polygon.points.size(), decimated_polygon.points.size());
    }
    #endif
}

void decimate_PolygonForSequentialSolver(double                 DP_tolerance,
					 const Slic3r::Polygon &polygon,
					 Slic3r::Polygon       &decimated_polygon,
					 bool                   extra_safety)
{
    decimate_PolygonForContainedness(DP_tolerance, polygon, polygon, decimated_polygon, extra_safety);
}

double calc_PolygonSequentialCutDepth(
    double DP_tolerance,
    const Slic3r::Polygon& polygon,
    SequentialCutDepthWork* work
)
{
    const size_t count = polygon.points.size();
    if (count < 3 || DP_tolerance <= 0.) {
        return 0.;
    }
    const BoundingBox box = get_extents(polygon);
    const Vec2d center(
        0.5 * (double(box.min.x()) + box.max.x()),
        0.5 * (double(box.min.y()) + box.max.y())
    );
    std::vector<Vec2d> points;
    points.reserve(count);
    for (const Point& point : polygon.points) {
        points.push_back(point.cast<double>() - center);
    }
    const auto unit = [](double angle) { return Vec2d(std::cos(angle), std::sin(angle)); };

    // The support function from the hull of the points (the same maximum as over all of them): the
    // vertex whose normal cone holds the angle, found by bisection over the angles of the outer
    // normals of the edges, and its neighbors, which cover the rounding at the ends of the cones.
    Slic3r::Polygon hull_polygon = Algorithms::Geometry::convex_hull(polygon.points);
    Algorithms::Polygon::make_counter_clockwise(hull_polygon);
    std::vector<Vec2d> hull;
    for (const Point& point : hull_polygon.points) {
        hull.push_back(point.cast<double>() - center);
    }
    std::vector<double> normal_angles;
    if (hull.size() >= 3) {
        for (size_t k = 0; k < hull.size(); ++k) {
            const Vec2d edge = hull[(k + 1) % hull.size()] - hull[k];
            double angle     = std::atan2(-edge.x(), edge.y());
            while (!normal_angles.empty() && angle < normal_angles.back()) {
                angle += 2. * M_PI;
            }
            normal_angles.push_back(angle);
        }
    }
    // Points on a line (a hull of fewer than 3 vertices): the support of the two extreme points.
    // When all points are within a unit of the line through the extremes, it is the maximum over
    // all of them up to that unit (1e-6 mm, far below the tolerance). Otherwise, the support of
    // all points, a safety net: a hull of fewer than 3 vertices has all its points on a line.
    std::vector<Vec2d> support_points;
    if (normal_angles.empty()) {
        const auto [first, last] = std::minmax_element(
            polygon.points.begin(),
            polygon.points.end(),
            [](const Point& a, const Point& b)
            { return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y()); }
        );
        const Vec2d start   = first->cast<double>() - center;
        const Vec2d line    = last->cast<double>() - center - start;
        const double length = line.norm();
        bool on_line        = true;
        for (const Vec2d& point : points) {
            const Vec2d offset = point - start;
            if (std::abs(line.x() * offset.y() - line.y() * offset.x()) > length) {
                on_line = false;
                break;
            }
        }
        if (on_line) {
            support_points = {start, start + line};
        } else {
            support_points = points;
        }
    }
    const auto support = [&](double angle)
    {
        const Vec2d direction = unit(angle);
        if (normal_angles.empty()) {
            double value = -std::numeric_limits<double>::infinity();
            for (const Vec2d& point : support_points) {
                value = std::max(value, direction.dot(point));
            }
            return value;
        }
        const double first = normal_angles.front();
        const double unwound =
            first + std::fmod(std::fmod(angle - first, 2. * M_PI) + 2. * M_PI, 2. * M_PI);
        const size_t edge = size_t(
            std::upper_bound(normal_angles.begin(), normal_angles.end(), unwound)
            - normal_angles.begin()
        );
        // The edge before the vertex has its normal at or below the angle.
        const size_t vertex = edge % hull.size();
        double value        = -std::numeric_limits<double>::infinity();
        for (size_t shift : {hull.size() - 1, size_t(0), size_t(1)}) {
            value = std::max(value, direction.dot(hull[(vertex + shift) % hull.size()]));
        }
        return value;
    };

    // The points within SEQ_POLYGON_CUT_SUPPORT_BAND of the support line in a direction, weighted
    // by how close they are to it; the weights change continuously with the points, whether a point
    // is a vertex of the hull or just inside it. Of more than SEQ_POLYGON_CUT_CANDIDATES points,
    // the weights are lowered by that of the next point after the closest ones, so that a point
    // which drops out of them has a weight of zero as it does.
    struct Candidate
    {
        size_t index;
        double weight;
    };

    const auto candidates = [&](double angle)
    {
        const Vec2d direction = unit(angle);
        const double value    = support(angle);
        std::vector<Candidate> result;
        for (size_t i = 0; i < points.size(); ++i) {
            const double weight =
                1. - (value - direction.dot(points[i])) / SEQ_POLYGON_CUT_SUPPORT_BAND;
            if (weight > 0.) {
                result.push_back({i, weight});
            }
        }
        if (work != nullptr) {
            work->point_visits += points.size();
        }
        if (result.size() > SEQ_POLYGON_CUT_CANDIDATES) {
            const auto heavier = [](const Candidate& a, const Candidate& b)
            { return a.weight > b.weight || (a.weight == b.weight && a.index < b.index); };
            std::nth_element(
                result.begin(),
                result.begin() + SEQ_POLYGON_CUT_CANDIDATES,
                result.end(),
                heavier
            );
            const double next_weight = result[SEQ_POLYGON_CUT_CANDIDATES].weight;
            result.resize(SEQ_POLYGON_CUT_CANDIDATES);
            std::vector<Candidate> lowered;
            for (const Candidate& candidate : result) {
                if (candidate.weight > next_weight) {
                    lowered.push_back({candidate.index, candidate.weight - next_weight});
                }
            }
            if (!lowered.empty()) {
                result = std::move(lowered);
            }
            // Otherwise more than SEQ_POLYGON_CUT_CANDIDATES points lie at the same distance from
            // the support line, all within the band: the first of them, with equal weights.
        }
        double sum = 0.;
        for (const Candidate& candidate : result) {
            sum += candidate.weight;
        }
        for (Candidate& candidate : result) {
            candidate.weight /= sum;
        }
        return result;
    };
    // The depth of a cut is counted fully up to the tolerance, then less, down to none at twice
    // the tolerance, which the decimation never cuts.
    const auto counted_depth = [DP_tolerance](double depth)
    {
        if (depth <= 0.) {
            return 0.;
        }
        if (depth <= DP_tolerance) {
            return depth;
        }
        return std::max(0., depth * (2. - depth / DP_tolerance));
    };

    double cut_depth = 0.;
    for (int k = 0; k < SEQ_POLYGON_CUT_DIRECTIONS; ++k) {
        const double angle = 2. * M_PI * (k + 0.5) / SEQ_POLYGON_CUT_DIRECTIONS;
        for (double half_span : SEQ_POLYGON_CUT_HALF_SPANS) {
            const std::vector<Candidate> starts = candidates(angle - half_span);
            const std::vector<Candidate> ends   = candidates(angle + half_span);
            double depth                        = 0.;
            for (const Candidate& start : starts) {
                for (const Candidate& end : ends) {
                    // The chord from the support point at one side of the span to that at the other,
                    // and how deep the polygon reaches beyond it, measured along its normal, which
                    // lies within the span.
                    const Vec2d chord = points[end.index] - points[start.index];
                    double normal_angle =
                        chord.squaredNorm() > 0. ? std::atan2(-chord.x(), chord.y()) : angle;
                    double offset      = std::remainder(normal_angle - angle, 2. * M_PI);
                    offset             = std::clamp(offset, -half_span, half_span);
                    normal_angle       = angle + offset;
                    const Vec2d normal = unit(normal_angle);
                    if (work != nullptr) {
                        ++work->chords;
                    }
                    // Where the normal is clamped, the nearer end of the chord bounds the cut.
                    const double chord_offset =
                        std::max(normal.dot(points[start.index]), normal.dot(points[end.index]));
                    depth += start.weight
                        * end.weight
                        * counted_depth(support(normal_angle) - chord_offset);
                }
            }
            cut_depth = std::max(cut_depth, depth);
        }
    }
    return cut_depth;
}

double calc_PolygonSequentialEnvelopeMargin(double DP_tolerance, const Slic3r::Polygon& polygon)
{
    // The decimation drops points of the polygon within the tolerance of a chord between kept
    // points, so its polygon may lie inside the hull by up to the depth of such a cut, and the
    // growth that covers the cut may shift it as far. The margin is full where the polygon allows
    // cuts of half the tolerance, and decreases with the depth of the cuts to none, as for a box:
    // the depth changes continuously with the points, and so does the margin.
    if (DP_tolerance <= 0.) {
        return 0.;
    }
    const double cut_depth = calc_PolygonSequentialCutDepth(DP_tolerance, polygon);
    // Cuts shallower than SEQ_POLYGON_CUT_DEPTH_NOISE are rounding of the arithmetic.
    const double weight = std::clamp(
        (cut_depth - SEQ_POLYGON_CUT_DEPTH_NOISE)
            / (0.5 * DP_tolerance - SEQ_POLYGON_CUT_DEPTH_NOISE),
        0.,
        1.
    );
    return weight * DP_tolerance * SEQ_POLYGON_ENVELOPE_MARGIN;
}

Slic3r::Polygon calc_PolygonSequentialEnvelope(double DP_tolerance, const Slic3r::Polygon& polygon)
{
    const BoundingBox polygon_box = get_extents(polygon);
    // The envelope reaches beyond the bounding box by at most the growth of its half diagonal, the
    // margin, the slack and its corners between the directions (less than 0.2 % of the size).
    const double half_size = 0.5
        * std::max(double(polygon_box.max.x()) - polygon_box.min.x(),
                   double(polygon_box.max.y()) - polygon_box.min.y());
    const double reach = 0.01 * half_size
        + 2. * SEQ_POLYGON_ENVELOPE_MARGIN * DP_tolerance
        + 10. * SEQ_SLICER_SCALE_FACTOR;
    if (std::max(
            {-double(polygon_box.min.x()),
             -double(polygon_box.min.y()),
             double(polygon_box.max.x()),
             double(polygon_box.max.y())}
        ) + reach
        > SEQ_POLYGON_DECIMATION_MAX_COORDINATE)
    {
        // Out of the range; the unreachable zones reject such a polygon.
        return calc_PolygonHullOrBox(polygon.points);
    }

    const double center_x = std::floor((double(polygon_box.min.x()) + polygon_box.max.x()) / 2);
    const double center_y = std::floor((double(polygon_box.min.y()) + polygon_box.max.y()) / 2);
    const int directions  = SEQ_POLYGON_ENVELOPE_DIRECTIONS;
    // The support lines u_k . (p - c) = d_k of the hull grown about the center c and by the margin,
    // see calc_PolygonSequentialEnvelopeMargin(). 2 units more cover the rounding of the vertices
    // (by less than 1 unit).
    const double margin = calc_PolygonSequentialEnvelopeMargin(DP_tolerance, polygon);
    std::vector<double> cosines(directions), sines(directions), distances(directions);
    for (int k = 0; k < directions; ++k) {
        const double angle = 2. * M_PI * k / directions;
        cosines[k]         = std::cos(angle);
        sines[k]           = std::sin(angle);
        double support     = -std::numeric_limits<double>::infinity();
        for (const Point& point : polygon.points) {
            support = std::max(
                support,
                cosines[k] * (point.x() - center_x) + sines[k] * (point.y() - center_y)
            );
        }
        distances[k] = std::max(0., support) * SEQ_POLYGON_DECIMATION_GROW_FACTOR + margin + 2.;
    }
    // The vertices are the intersections of the lines in consecutive directions: every line
    // touches the envelope, as it touches the grown hull, which the envelope contains.
    Slic3r::Polygon envelope;
    for (int k = 0; k < directions; ++k) {
        const int l      = (k + 1) % directions;
        const double det = cosines[k] * sines[l] - cosines[l] * sines[k];
        const double x   = (distances[k] * sines[l] - distances[l] * sines[k]) / det;
        const double y   = (cosines[k] * distances[l] - cosines[l] * distances[k]) / det;
        const Point
            vertex(coord_t(std::llround(center_x + x)), coord_t(std::llround(center_y + y)));
        if (envelope.points.empty() || envelope.points.back() != vertex) {
            envelope.points.push_back(vertex);
        }
    }
    while (envelope.points.size() > 1 && envelope.points.front() == envelope.points.back()) {
        envelope.points.pop_back();
    }
    return envelope;
}


void prepare_PolygonForSequentialSolver(
    const SolverConfiguration& solver_configuration,
    const Slic3r::Polygon& polygon,
    Slic3r::Polygon& prepared_polygon,
    std::vector<Slic3r::Polygon>& references,
    bool extra_safety
)
{
    references.clear();
    if (solver_configuration.decimation_precision == SEQ_DECIMATION_PRECISION_UNDEFINED) {
        prepared_polygon = polygon;
        Algorithms::Polygon::make_counter_clockwise(prepared_polygon);
        return;
    }
    const double DP_tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    const Slic3r::Polygon envelope = calc_PolygonSequentialEnvelope(DP_tolerance, polygon);
    if (!extra_safety) {
        // The check: the envelope alone. The decimated polygon depends on float noise wherever the
        // decimation has a tie (vertices equally far from a chord, a vertex at the tolerance), and
        // its growth then jumps, by up to the size of the polygon; the envelope does not. Its solver
        // polygons contain the conversion of the polygon itself.
        prepared_polygon = envelope;
        references       = {polygon};
        return;
    }

    // The arrangement, as before the check was reduced to the envelope: the decimation of the
    // polygon, which has few vertices, grown to contain the envelope and the decimated polygon
    // (where its growth goes further than the envelope: the center of the growth close to a kept
    // edge, or the bounding box of a polygon that the decimation reduces to fewer than 4
    // vertices), and the references whose conversion to the grid its solver polygons contain:
    // that hull, the decimated polygon, and the envelope and the polygon as the check has them.
    Slic3r::Polygon decimated_polygon;
    decimate_PolygonForSequentialSolver(DP_tolerance, polygon, decimated_polygon, false);
    Slic3r::Points points = envelope.points;
    points.insert(points.end(), decimated_polygon.points.begin(), decimated_polygon.points.end());
    const Slic3r::Polygon covered_polygon = calc_PolygonHullOrBox(points);

    decimate_PolygonForContainedness(
        DP_tolerance,
        polygon,
        covered_polygon,
        prepared_polygon,
        true
    );
    references = {covered_polygon, decimated_polygon, envelope, polygon};
}


void prepare_PolygonForSequentialSolver(
    const SolverConfiguration& solver_configuration,
    const Slic3r::Polygon& polygon,
    Slic3r::Polygon& prepared_polygon,
    bool extra_safety
)
{
    std::vector<Slic3r::Polygon> references;
    prepare_PolygonForSequentialSolver(solver_configuration, polygon, prepared_polygon, references, extra_safety);
}


void extend_PolygonConvexUnreachableZone(const SolverConfiguration          &SEQ_UNUSED(solver_configuration),
					 const Slic3r::Polygon              &polygon,
					 const std::vector<Slic3r::Polygon> &extruder_polygons,
					 std::vector<Slic3r::Polygon>       &unreachable_polygons)
{
    if (!polygon.points.empty())
    {
	ClipperLib::Paths paths;
	
	for (unsigned int i = 0; i < extruder_polygons.size(); ++i)
	{
	    ClipperLib::MinkowskiSum(extruder_polygons[i].points, polygon.points, paths, true);
	    
	    for (unsigned int j = 0; j < paths.size(); ++j)
	    {
		unreachable_polygons.push_back(Polygon(paths[j]));
	    }
	}
    }
}


void extend_PolygonBoxUnreachableZone(const SolverConfiguration          &SEQ_UNUSED(solver_configuration),
				      const Slic3r::Polygon              &polygon,
				      const std::vector<Slic3r::Polygon> &extruder_polygons,
				      std::vector<Slic3r::Polygon>       &unreachable_polygons)
{
    if (!polygon.points.empty())
    {
	BoundingBox polygon_box = get_extents(polygon);
    
	for (unsigned int i = 0; i < extruder_polygons.size(); ++i)
	{
	    BoundingBox extruder_box = get_extents(extruder_polygons[i]);
	
	    coord_t min_x = polygon_box.min.x() + extruder_box.min.x();
	    coord_t min_y = polygon_box.min.y() + extruder_box.min.y();
	    
	    coord_t max_x = polygon_box.max.x() + extruder_box.max.x();
	    coord_t max_y = polygon_box.max.y() + extruder_box.max.y();
	    
	    unreachable_polygons.push_back(Polygon({ { min_x, min_y },
						    { max_x, min_y },
						    { max_x, max_y },
						    { min_x, max_y } }));
	}
    }
}


void prepare_ExtruderPolygons(const SolverConfiguration                  &solver_configuration,
			      const PrinterGeometry                      &printer_geometry,
			      const ObjectToPrint                        &object_to_print,
			      std::vector<Slic3r::Polygon>               &convex_level_polygons,
			      std::vector<Slic3r::Polygon>               &box_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &convex_level_references,
			      std::vector<std::vector<Slic3r::Polygon> > &box_level_references,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			      bool                                        extra_safety)
{
    for (unsigned int j = 0; j < object_to_print.pgns_at_height.size(); ++j)
    {
	coord_t height = object_to_print.pgns_at_height[j].first;
	const Polygon &polygon = object_to_print.pgns_at_height[j].second;

	if (!polygon.points.empty())
	{
	    // The unreachable zones add the extruder slices to the polygon in coordinates that must
	    // stay within the range of the 32-bit Clipper; checked on the polygon as given, before any
	    // hull or decimation, and on the polygon of the solver below. Out of the range where it is
	    // either way, the object can be prepared again about its center, see
	    // prepare_ExtruderPolygonsAboutCenter(); a polygon larger than the plate is too large
	    // wherever it is (the polygon of the solver contains it).
	    std::map<coord_t, std::vector<Polygon> >::const_iterator range_slice = printer_geometry.extruder_slices.find(height);
	    if (range_slice != printer_geometry.extruder_slices.end()
		&& !check_PolygonUnreachableZoneRange(polygon, range_slice->second))
	    {
		if (!check_PolygonSizeFitToPlate(solver_configuration, SEQ_SLICER_SCALE_FACTOR, polygon))
		{
		    throw ObjectTooLargeException("OBJECT TOO LARGE");
		}
		throw ObjectOutOfRangeException(object_to_print.id);
	    }

	    Polygon decimated_polygon;
	    std::vector<Polygon> references;
	    prepare_PolygonForSequentialSolver(solver_configuration, polygon, decimated_polygon, references, extra_safety);
	    
	    // The decimated polygon is grown to contain the original one. Objects placed by the caller
	    // (no extra safety) are checked to fit the plate by their own polygon, so that an object
	    // that fits is not rejected by this growth. The arrangement keeps the grown polygon.
	    const Polygon &fit_polygon = extra_safety ? decimated_polygon : polygon;
	    if (!check_PolygonSizeFitToPlate(solver_configuration, SEQ_SLICER_SCALE_FACTOR, fit_polygon))
	    {
		#ifdef SEQ_DEBUG
		{
		    printf("Object too large to fit onto plate.\n");
		}
		#endif
		throw ObjectTooLargeException("OBJECT TOO LARGE");
	    }
	    
	    if (range_slice != printer_geometry.extruder_slices.end()
		&& !check_PolygonUnreachableZoneRange(decimated_polygon, range_slice->second))
	    {
		throw ObjectOutOfRangeException(object_to_print.id);
	    }

	    if (printer_geometry.convex_heights.find(height) != printer_geometry.convex_heights.end())
	    {
		std::map<coord_t, std::vector<Polygon> >::const_iterator extruder_slice = printer_geometry.extruder_slices.find(height);
		assert(extruder_slice != printer_geometry.extruder_slices.end());
		
		convex_level_polygons.push_back(decimated_polygon);
		convex_level_references.push_back(references);
		extruder_convex_level_polygons.push_back(extruder_slice->second);
	    }
	    else if (printer_geometry.box_heights.find(height) != printer_geometry.box_heights.end())
	    {
		std::map<coord_t, std::vector<Polygon> >::const_iterator extruder_slice = printer_geometry.extruder_slices.find(height);
		assert(extruder_slice != printer_geometry.extruder_slices.end());
		
		box_level_polygons.push_back(decimated_polygon);
		box_level_references.push_back(references);
		extruder_box_level_polygons.push_back(extruder_slice->second);
	    }
	    else
	    {
		throw std::runtime_error("MISMATCH BETWEEN OBJECT AND PRINTER SLICE HEIGHTS.");
	    }
	}
    }
}


void prepare_ExtruderPolygons(const SolverConfiguration                  &solver_configuration,
			      const PrinterGeometry                      &printer_geometry,
			      const ObjectToPrint                        &object_to_print,
			      std::vector<Slic3r::Polygon>               &convex_level_polygons,
			      std::vector<Slic3r::Polygon>               &box_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			      bool                                        extra_safety)
{
    std::vector<std::vector<Slic3r::Polygon> > convex_level_references;
    std::vector<std::vector<Slic3r::Polygon> > box_level_references;

    prepare_ExtruderPolygons(solver_configuration,
			     printer_geometry,
			     object_to_print,
			     convex_level_polygons,
			     box_level_polygons,
			     convex_level_references,
			     box_level_references,
			     extruder_convex_level_polygons,
			     extruder_box_level_polygons,
			     extra_safety);
}


Slic3r::Polygon prepare_ObjectPolygonForSequentialSolver(const Slic3r::Polygon              &polygon,
							 const std::vector<Slic3r::Polygon> &references)
{
    std::vector<Slic3r::Points> point_sets = {polygon.points};
    for (const Slic3r::Polygon& reference : references) {
        point_sets.push_back(reference.points);
    }
    return convert_NestedPointsForSequentialSolver(point_sets);
}


void prepare_ObjectPolygons(const SolverConfiguration                        &solver_configuration,
			    const std::vector<Slic3r::Polygon>               &convex_level_polygons,
			    const std::vector<Slic3r::Polygon>               &box_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &convex_level_references,
			    const std::vector<std::vector<Slic3r::Polygon> > &box_level_references,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			    Slic3r::Polygon                                  &object_polygon,
			    std::vector<Slic3r::Polygon>                     &unreachable_polygons)
{
    prepare_UnreachableZonePolygons(solver_configuration,
				    convex_level_polygons,
				    box_level_polygons,
				    convex_level_references,
				    box_level_references,
				    extruder_convex_level_polygons,
				    extruder_box_level_polygons,
				    unreachable_polygons);

    assert(convex_level_polygons.size() >= 1);
    object_polygon = prepare_ObjectPolygonForSequentialSolver(
        convex_level_polygons[0],
        convex_level_references.empty() ? std::vector<Slic3r::Polygon>{} : convex_level_references[0]
    );
}


void prepare_ObjectPolygons(const SolverConfiguration                        &solver_configuration,
			    const std::vector<Slic3r::Polygon>               &convex_level_polygons,
			    const std::vector<Slic3r::Polygon>               &box_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			    Slic3r::Polygon                                  &object_polygon,
			    std::vector<Slic3r::Polygon>                     &unreachable_polygons)
{
    prepare_ObjectPolygons(solver_configuration,
			   convex_level_polygons,
			   box_level_polygons,
			   std::vector<std::vector<Slic3r::Polygon> >(convex_level_polygons.size()),
			   std::vector<std::vector<Slic3r::Polygon> >(box_level_polygons.size()),
			   extruder_convex_level_polygons,
			   extruder_box_level_polygons,
			   object_polygon,
			   unreachable_polygons);
}


// The unreachable zone of the polygon and of its references with one extruder polygon, in the
// coordinates of the solver: the Minkowski sums at a convex level (the paths of Clipper, as the
// zones without references were, and the sums of the vertices, whose hull contains them), the sums
// of the bounding boxes at a box level.
static Slic3r::Polygon prepare_UnreachableZoneForSequentialSolver(const Slic3r::Polygon              &polygon,
								  const std::vector<Slic3r::Polygon> &references,
								  const Slic3r::Polygon              &extruder_polygon,
								  bool                                convex_level)
{
    std::vector<Slic3r::Points> point_sets;
    const auto add = [&](const Slic3r::Polygon &source) {
	point_sets.emplace_back();
	Slic3r::Points &points = point_sets.back();
	if (source.points.empty() || extruder_polygon.points.empty()) {
	    return;
	}
	if (convex_level) {
	    ClipperLib::Paths paths;
	    ClipperLib::MinkowskiSum(extruder_polygon.points, source.points, paths, true);
	    for (const auto &path : paths) {
		const Slic3r::Polygon path_polygon(path);
		points.insert(points.end(), path_polygon.points.begin(), path_polygon.points.end());
	    }
	    for (const Point &point : source.points) {
		for (const Point &extruder_point : extruder_polygon.points) {
		    points.push_back(point + extruder_point);
		}
	    }
	} else {
	    const BoundingBox box          = get_extents(source);
	    const BoundingBox extruder_box = get_extents(extruder_polygon);
	    const Point min = box.min + extruder_box.min;
	    const Point max = box.max + extruder_box.max;
	    points.insert(points.end(), {min, {max.x(), min.y()}, max, {min.x(), max.y()}});
	}
    };
    add(polygon);
    for (const Slic3r::Polygon &reference : references) {
	add(reference);
    }
    return convert_NestedPointsForSequentialSolver(point_sets);
}


void prepare_UnreachableZonePolygons(const SolverConfiguration                        &solver_configuration,
				     const Slic3r::Polygon                            &polygon,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,					
				     std::vector<Slic3r::Polygon>                     &unreachable_polygons)
{
    prepare_UnreachableZonePolygons(solver_configuration,
				    std::vector<Slic3r::Polygon>(extruder_convex_level_polygons.size(), polygon),
				    std::vector<Slic3r::Polygon>(extruder_box_level_polygons.size(), polygon),
				    extruder_convex_level_polygons,
				    extruder_box_level_polygons,
				    unreachable_polygons);
}


void prepare_UnreachableZonePolygons(const SolverConfiguration                        &solver_configuration,
				     const std::vector<Slic3r::Polygon>               &convex_level_polygons,
				     const std::vector<Slic3r::Polygon>               &box_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &convex_level_references,
				     const std::vector<std::vector<Slic3r::Polygon> > &box_level_references,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
				     std::vector<Slic3r::Polygon>                     &unreachable_polygons)
{
    assert(extruder_convex_level_polygons.size() == convex_level_polygons.size());
    assert(extruder_box_level_polygons.size() == box_level_polygons.size());
    static const std::vector<Slic3r::Polygon> no_references;

    // The zones of every level in the coordinates of the solver, so that the levels that other
    // levels consume are found among the polygons that the solver receives.
    std::vector<std::vector<Slic3r::Polygon> > level_unreachable_polygons;
    const auto add_level = [&](const Slic3r::Polygon              &polygon,
			       const std::vector<Slic3r::Polygon> &references,
			       const std::vector<Slic3r::Polygon> &extruder_polygons,
			       bool                                convex_level) {
	std::vector<Slic3r::Polygon> level_polygons;
	if (!polygon.points.empty()) {
	    // The range of Clipper, which every caller meets (the overloads for printer types did not
	    // check it before): for the Minkowski sums of a convex level, and for the sums of the
	    // bounding boxes of a box level, which are computed in coord_t.
	    bool in_range = check_PolygonUnreachableZoneRange(polygon, extruder_polygons);
	    for (const Slic3r::Polygon &reference : references) {
		in_range = in_range && check_PolygonUnreachableZoneRange(reference, extruder_polygons);
	    }
	    if (!in_range) {
		throw ObjectTooLargeException("OBJECT TOO LARGE");
	    }
	    for (const Slic3r::Polygon &extruder_polygon : extruder_polygons) {
		Slic3r::Polygon zone = prepare_UnreachableZoneForSequentialSolver(polygon, references, extruder_polygon, convex_level);
		if (!zone.points.empty()) {
		    level_polygons.push_back(std::move(zone));
		}
	    }
	}
	level_unreachable_polygons.push_back(std::move(level_polygons));
    };
    for (unsigned int i = 0; i < extruder_convex_level_polygons.size(); ++i)
    {
	add_level(convex_level_polygons[i],
		  i < convex_level_references.size() ? convex_level_references[i] : no_references,
		  extruder_convex_level_polygons[i],
		  true);
    }
    for (unsigned int i = 0; i < extruder_box_level_polygons.size(); ++i)
    {
	add_level(box_level_polygons[i],
		  i < box_level_references.size() ? box_level_references[i] : no_references,
		  extruder_box_level_polygons[i],
		  false);
    }
    level_unreachable_polygons = simplify_UnreachableZonePolygons(level_unreachable_polygons);

    for (const std::vector<Slic3r::Polygon> &level_polygons : level_unreachable_polygons)
    {
	unreachable_polygons.insert(unreachable_polygons.end(), level_polygons.begin(), level_polygons.end());
    }
}


void prepare_UnreachableZonePolygons(const SolverConfiguration                        &solver_configuration,
				     const std::vector<Slic3r::Polygon>               &convex_level_polygons,
				     const std::vector<Slic3r::Polygon>               &box_level_polygons,					
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,					
				     std::vector<Slic3r::Polygon>                     &unreachable_polygons)
{
    prepare_UnreachableZonePolygons(solver_configuration,
				    convex_level_polygons,
				    box_level_polygons,
				    std::vector<std::vector<Slic3r::Polygon> >(convex_level_polygons.size()),
				    std::vector<std::vector<Slic3r::Polygon> >(box_level_polygons.size()),
				    extruder_convex_level_polygons,
				    extruder_box_level_polygons,
				    unreachable_polygons);
}



bool check_PolygonSizeFitToPlate(const SolverConfiguration &solver_configuration, const Slic3r::Polygon &polygon)
{
    return check_PolygonSizeFitToPlate(solver_configuration, 1, polygon);
}

bool check_PolygonPositionWithinPlate(const SolverConfiguration &solver_configuration, coord_t x, coord_t y, const Slic3r::Polygon &polygon)
{
    BoundingBox polygon_box = get_extents(polygon);

    if (solver_configuration.plate_bounding_polygon.points.size() == 0)
    {
	if (x + polygon_box.min.x() < solver_configuration.plate_bounding_box.min.x() || x + polygon_box.max.x() > solver_configuration.plate_bounding_box.max.x())
	{
	    return false;
	}
	if (y + polygon_box.min.y() < solver_configuration.plate_bounding_box.min.y() || y + polygon_box.max.y() > solver_configuration.plate_bounding_box.max.y())    
	{
	    return false;
	}
    }
    else
    {
	if (   contains(solver_configuration.plate_bounding_polygon, Point(x + polygon_box.min.x(), y + polygon_box.min.y()))
	    && contains(solver_configuration.plate_bounding_polygon, Point(x + polygon_box.max.x(), y + polygon_box.min.y()))
	    && contains(solver_configuration.plate_bounding_polygon, Point(x + polygon_box.max.x(), y + polygon_box.max.y()))
	    && contains(solver_configuration.plate_bounding_polygon, Point(x + polygon_box.min.x(), y + polygon_box.max.y())))
	{
	    return true;
	}
	else
	{
	    return false;
	}
    }
    return true;
}


bool check_PolygonSizeFitToPlate(const SolverConfiguration &solver_configuration, coord_t scale_factor, const Slic3r::Polygon &polygon)
{
    // The extents in 64 bits: those of a polygon spanning coord_t do not fit it.
    const BoundingBox polygon_box = get_extents(polygon);
    const BoundingBox plate_box   = solver_configuration.plate_bounding_polygon.points.empty() ?
          solver_configuration.plate_bounding_box :
          get_extents(solver_configuration.plate_bounding_polygon);

    const int64_t polygon_width  = int64_t{polygon_box.max.x()} - polygon_box.min.x();
    const int64_t polygon_height = int64_t{polygon_box.max.y()} - polygon_box.min.y();
    const int64_t plate_width    = (int64_t{plate_box.max.x()} - plate_box.min.x()) * scale_factor;
    const int64_t plate_height   = (int64_t{plate_box.max.y()} - plate_box.min.y()) * scale_factor;

    return polygon_width <= plate_width && polygon_height <= plate_height;
}


bool check_PolygonPositionWithinPlate(const SolverConfiguration &solver_configuration, coord_t scale_factor, coord_t x, coord_t y, const Slic3r::Polygon &polygon)
{
    BoundingBox polygon_box = get_extents(polygon);

    #ifdef SEQ_DEBUG
    {
	printf("x: %d,%d\n", polygon_box.min.x() + x, polygon_box.max.x() + x);
	printf("y: %d,%d\n", polygon_box.min.y() + y, polygon_box.max.y() + y);
	printf("X: %d\n", (solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x()) * scale_factor);
	printf("Y: %d\n", (solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.x()) * scale_factor);
    }
    #endif

    if (solver_configuration.plate_bounding_polygon.points.size() == 0)
    {
	if (x + polygon_box.min.x() < solver_configuration.plate_bounding_box.min.x() * scale_factor || x + polygon_box.max.x() > solver_configuration.plate_bounding_box.max.x() * scale_factor)
	{
	    return false;
	}
	if (y + polygon_box.min.y() < solver_configuration.plate_bounding_box.min.y() * scale_factor || y + polygon_box.max.y() > solver_configuration.plate_bounding_box.max.y() * scale_factor)
	{
	    return false;
	}
    }
    else
    {
	Polygon plate_polygon = solver_configuration.plate_bounding_polygon;

	for (unsigned int i = 0; i < plate_polygon.points.size(); ++i)
	{
	    plate_polygon.points[i] *= scale_factor;
	}    
	if (   contains(plate_polygon, Point(x + polygon_box.min.x(), y + polygon_box.min.y()))
	    && contains(plate_polygon, Point(x + polygon_box.max.x(), y + polygon_box.min.y()))
	    && contains(plate_polygon, Point(x + polygon_box.max.x(), y + polygon_box.max.y()))
	    && contains(plate_polygon, Point(x + polygon_box.min.x(), y + polygon_box.max.y())))
	{
	    return true;
	}
	else
	{
	    return false;
	}
    }    
    return true;    
}


/*----------------------------------------------------------------*/

bool check_PolygonConsumation(const std::vector<Slic3r::Polygon> &polygons, const std::vector<Slic3r::Polygon> &consumer_polygons)
{
    std::vector<Slic3r::Polygon> polygons_to_clip;
    std::vector<Slic3r::Polygon> next_polygons_to_clip;	       

    polygons_to_clip = polygons;
				    
    for (unsigned int poly_cons = 0; poly_cons < consumer_polygons.size(); ++poly_cons)
    {
	for (unsigned int clip_poly = 0; clip_poly < polygons_to_clip.size(); ++clip_poly)
	{
	    Slic3r::Polygons clip_result;
	    clip_result = diff(polygons_to_clip[clip_poly], consumer_polygons[poly_cons]);
	    
	    for (const auto& clipped_polygon: clip_result)
	    {
		next_polygons_to_clip.push_back(clipped_polygon);
	    }
	}
	polygons_to_clip = next_polygons_to_clip;
    }
    
    if (polygons_to_clip.empty())
    {
	return true;
    }
    return false;
}


std::vector<std::vector<Slic3r::Polygon> > simplify_UnreachableZonePolygons(const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    std::vector<std::vector<Slic3r::Polygon> > simplified_unreachable_polygons;

    for (unsigned int i = 0; i < unreachable_polygons.size(); ++i)
    {
	bool consumed = false;
	
	for (unsigned int j = 0; j < unreachable_polygons.size(); ++j)
	{
	    if (i != j)
	    {
		double area_i = calc_PolygonUnreachableZoneArea(unreachable_polygons[i]);
		double area_j = calc_PolygonUnreachableZoneArea(unreachable_polygons[j]);

		if (area_j > area_i)
		{
		    if (check_PolygonConsumation(unreachable_polygons[i], unreachable_polygons[j]))
		    {
			#ifdef SEQ_DEBUG
			{
			    printf("Consumed: %d vs %d\n", i, j);
			}
			#endif
			consumed = true;
			break;
		    }
		}
	    }
	}
	if (!consumed)
	{	    
	    simplified_unreachable_polygons.push_back(unreachable_polygons[i]);
	}
    }

    return simplified_unreachable_polygons;
}


void glue_LowObjects(std::vector<SolvableObject> &solvable_objects)
{
    int low = 0;
	
    for (unsigned int i = 0; i < solvable_objects.size(); ++i)
    {	
	double polygon_area = calc_PolygonArea(solvable_objects[i].polygon);
	double unreachable_area = calc_PolygonUnreachableZoneArea(solvable_objects[i].polygon, solvable_objects[i].unreachable_polygons);	

	if (2 * polygon_area > unreachable_area)
	{
	    if (++low >= 2)
	    {
		assert(i > 0);
		solvable_objects[i-1].lepox_to_next = true;
		low = 1;
	    }
	}
	else
	{
	    low = 0;
	}
    }
}


/*----------------------------------------------------------------*/

double calc_PolygonArea(const Slic3r::Polygon &polygon)
{
    Polygons overlapping_polygons;

    overlapping_polygons.push_back(polygon);
    ExPolygons union_polygons = union_ex(overlapping_polygons);    

    double area = 0;
    for (const auto& union_polygon: union_polygons)
    {
	area += union_polygon.area();
    }

    return area;    
}



double calc_PolygonUnreachableZoneArea(const std::vector<Slic3r::Polygon> &unreachable_polygons)
{
    Polygons overlapping_polygons;

    for (const auto& unreachable_polygon: unreachable_polygons)
    {
	overlapping_polygons.push_back(unreachable_polygon);
    }
    ExPolygons union_polygons = union_ex(overlapping_polygons);

    double area = 0;
    for (const auto& union_polygon: union_polygons)
    {
	area += union_polygon.area();
    }

    return area;
}


double calc_PolygonUnreachableZoneArea(const Slic3r::Polygon              &polygon,
				       const std::vector<Slic3r::Polygon> &unreachable_polygons)
{
    Polygons overlapping_polygons;

    overlapping_polygons.push_back(polygon);
    for (const auto& unreachable_polygon: unreachable_polygons)
    {
	overlapping_polygons.push_back(unreachable_polygon);
    }
    ExPolygons union_polygons = union_ex(overlapping_polygons);

    double area = 0;
    for (const auto& union_polygon: union_polygons)
    {
	area += union_polygon.area();
    }

    return area;
}


double calc_PolygonArea(const std::vector<Slic3r::Polygon> &polygons)
{
    double area = 0;

    for (const auto &polygon: polygons)
    {
	area += calc_PolygonArea(polygon);
    }
    return area;
}


double calc_PolygonArea(const std::vector<int>             &fixed,
			const std::vector<int>             &undecided,
			const std::vector<Slic3r::Polygon> &polygons)
{
    double area = 0;

    for (unsigned int i = 0; i < fixed.size(); ++i)
    {
	area += calc_PolygonArea(polygons[i]);
    }
    for (unsigned int i = 0; i < undecided.size(); ++i)
    {
	area += calc_PolygonArea(polygons[i]);
    }
    
    return area;    
}


double calc_PolygonUnreachableZoneArea(const std::vector<Slic3r::Polygon>               &polygons,
				       const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    assert(polygons.size() == unreachable_polygons.size());
    double area = 0;
    
    for (unsigned int i = 0; i < polygons.size(); ++i)
    {
	area += calc_PolygonUnreachableZoneArea(polygons[i], unreachable_polygons[i]);
    }

    return area;
}


/*----------------------------------------------------------------*/

} // namespace Sequential

