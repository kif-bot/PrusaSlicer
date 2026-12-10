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

#ifndef __SEQ_PREPROCESS_HPP__
#define __SEQ_PREPROCESS_HPP__


/*----------------------------------------------------------------*/

#include <cstdint>
#include <limits>

#include "seq_sequential.hpp"


/*----------------------------------------------------------------*/

namespace Sequential
{


/*----------------------------------------------------------------*/

const coord_t SEQ_SLICER_SCALE_FACTOR = 100000;    
const double SEQ_POLYGON_DECIMATION_GROW_FACTOR = 1.005;
// The decimated polygon is grown at most this many times (about 146 times its size) to contain
// the original one; then a polygon known to contain it is used instead.
const int SEQ_POLYGON_DECIMATION_MAX_GROWTHS = 1000;
// How far the decimated polygon may grow beyond the bounding box of the original one: 10 % of the
// larger side of that box, at least 10 mm. Growing about the center moves an edge at distance r
// from it by r * (factor - 1), so it covers a vertex dropped within the decimation tolerance t
// (at most 0.65 mm) after growing the box by about t * size / (2 * r), in steps of 0.25 % of the
// size a side. For convex hulls of 1 to 300 mm the median is 0.5 % of the size and 90 % stay
// within 2.3 %; growing further happens when a kept edge passes close to the center, as for thin
// parts, and then the growth falls back to a polygon known to contain the original one. This keeps
// the polygon, and the unreachable zones built from it, close to the size of the object.
const coord_t SEQ_POLYGON_DECIMATION_MAX_EXTENSION         = 100 * SEQ_SLICER_SCALE_FACTOR;
const double SEQ_POLYGON_DECIMATION_MAX_RELATIVE_EXTENSION = 0.1;
// The largest absolute coordinate of a grown polygon: half the range of coord_t, so that the sum
// of two coordinates (the center of the bounding box) is representable, less 1 mm for the
// rectangle that the decimation falls back to. A backstop to the bound relative to the original
// polygon.
const coord_t SEQ_POLYGON_DECIMATION_MAX_COORDINATE =
    std::numeric_limits<coord_t>::max() / 2 - 10 * SEQ_SLICER_SCALE_FACTOR;
  

/*----------------------------------------------------------------*/

struct ObjectToPrint;
    
    
/*----------------------------------------------------------------*/    

extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S;

extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_ALL_LEVELS_MK3S;
extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S;
extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S;


extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK4;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK4;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK4;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK4;

extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_ALL_LEVELS_MK4;
extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK4;
extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK4;

extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_XL;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_XL;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_XL;
extern const std::vector<Slic3r::Polygon> SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_XL;

extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_ALL_LEVELS_XL;
extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_XL;
extern const std::vector<std::vector<Slic3r::Polygon> > SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_XL;        


/*----------------------------------------------------------------*/

Rational scaleDown_CoordinateForSequentialSolver(coord_t x);
// As above, for a coordinate in 64 bits: a scheduled position plus the shift of its object, which
// need not fit coord_t.
Rational scaleDown_CoordinateForSequentialSolver(int64_t x);
    
void scaleDown_PolygonForSequentialSolver(const Slic3r::Polygon &polygon,
					  Slic3r::Polygon       &scaled_polygon);

void scaleDown_PolygonForSequentialSolver(coord_t                scale_factor,
					  const Slic3r::Polygon &polygon,
					  Slic3r::Polygon       &scaled_polygon);

Slic3r::Polygon scaleDown_PolygonForSequentialSolver(coord_t scale_factor, const Slic3r::Polygon &polygon);


void scaleUp_PositionForSlicer(const Rational &position_X,
			       const Rational &position_Y,			       
			       coord_t        &scaled_position_X,
			       coord_t        &scaled_position_Y);

void scaleUp_PositionForSlicer(coord_t         scale_factor,
			       const Rational &position_X,
			       const Rational &position_Y,			       
			       coord_t        &scaled_position_X,
			       coord_t        &scaled_position_Y);    

// As scaleUp_PositionForSlicer() above, the same truncation of the rational position, with the
// result kept in 64 bits: a position of an object moved by an ObjectShift can leave coord_t before
// the shift is taken back.
void scaleUp_PositionForSlicer(
    const Rational& position_X,
    const Rational& position_Y,
    int64_t& scaled_position_X,
    int64_t& scaled_position_Y
);

void scaleUp_PositionForSlicer(double   position_X,
			       double   position_Y,
			       coord_t &scaled_position_X,
			       coord_t &scaled_position_Y);

void scaleUp_PositionForSlicer(coord_t  scale_factor,
			       double   position_X,
			       double   position_Y,
			       coord_t &scaled_position_X,
			       coord_t &scaled_position_Y);			           

Slic3r::Polygon scaleUp_PolygonForSlicer(const Slic3r::Polygon &polygon);
Slic3r::Polygon scaleUp_PolygonForSlicer(coord_t scale_factor, const Slic3r::Polygon &polygon);
    
Slic3r::Polygon scaleUp_PolygonForSlicer(const Slic3r::Polygon &polygon, double x_pos, double y_pos);
Slic3r::Polygon scaleUp_PolygonForSlicer(coord_t scale_factor, const Slic3r::Polygon &polygon, double x_pos, double y_pos);

Slic3r::Polygon truncate_PolygonAsSeenBySequentialSolver(coord_t scale_factor, const Slic3r::Polygon &polygon);
    
void ground_PolygonByBoundingBox(Slic3r::Polygon &polygon);
void ground_PolygonByFirstPoint(Slic3r::Polygon &polygon);
    
void shift_Polygon(Slic3r::Polygon &polygon, coord_t x_offset, coord_t y_offset);
void shift_Polygon(Slic3r::Polygon &polygon, const Slic3r::Point &offset);    

    
/*----------------------------------------------------------------*/
    
Slic3r::Polygon transform_UpsideDown(const SolverConfiguration &solver_configuration, const Slic3r::Polygon &polygon);
Slic3r::Polygon transform_UpsideDown(const SolverConfiguration &solver_configuration, coord_t scale_factor, const Slic3r::Polygon &polygon);    
    
void transform_UpsideDown(const SolverConfiguration &solver_configuration,
			  const coord_t             &scaled_x_pos,
			  const coord_t             &scaled_y_pos,
			  coord_t                   &transformed_x_pos,
			  coord_t                   &transformed_y_pos);

void transform_UpsideDown(const SolverConfiguration &solver_configuration,
			  coord_t                    scale_factor,
			  const coord_t             &scaled_x_pos,
			  const coord_t             &scaled_y_pos,
			  coord_t                   &transformed_x_pos,
			  coord_t                   &transformed_y_pos);    

    
/*----------------------------------------------------------------*/

void grow_PolygonForContainedness(coord_t center_x, coord_t center_y, Slic3r::Polygon &polygon);
// Whether grow_PolygonForContainedness() keeps the polygon within the bounding box of the original
// polygon grown by calc_PolygonDecimationMaxExtension(), and every coordinate within
// SEQ_POLYGON_DECIMATION_MAX_COORDINATE; computed without changing the polygon and without
// overflow.
// How far a polygon with the bounding box may grow beyond it, see
// SEQ_POLYGON_DECIMATION_MAX_EXTENSION.
coord_t calc_PolygonDecimationMaxExtension(const BoundingBox& original_box);
bool can_grow_PolygonForContainedness(
    coord_t center_x,
    coord_t center_y,
    const BoundingBox& original_box,
    const Slic3r::Polygon& polygon
);
// Whether the unreachable zones of the polygon with the extruder slices stay within
// SEQ_CLIPPER_MAX_COORDINATE: the largest absolute coordinate of the polygon plus that of a slice.
bool check_PolygonUnreachableZoneRange(
    const Slic3r::Polygon& polygon,
    const std::vector<Slic3r::Polygon>& extruder_polygons
);

// A shift of an object by a whole number of steps of the solver (multiples of
// SEQ_SLICER_SCALE_FACTOR). It is kept in 64 bits: rounded to a step, the center of an object close
// to an end of the range of coord_t can leave that range.
struct ObjectShift
{
    int64_t x = 0;
    int64_t y = 0;

    bool operator==(const ObjectShift&) const = default;
};

// The center of the bounding box of the polygons of the object, rounded to the nearest multiple of
// SEQ_SLICER_SCALE_FACTOR; zero for an object without polygons.
ObjectShift calc_ObjectCenterShift(const ObjectToPrint& object_to_print);
// The object with its polygons moved by -shift, computed in 64 bits. Throws
// ObjectOutOfRangeException with the id of the object when a moved vertex leaves coord_t.
ObjectToPrint shift_ObjectToPrint(const ObjectToPrint& object_to_print, const ObjectShift& shift);

void decimate_PolygonForSequentialSolver(const SolverConfiguration &solver_configuration,
					 const Slic3r::Polygon     &polygon,
					 Slic3r::Polygon           &scale_down_polygon,
					 bool                       extra_safety);

void decimate_PolygonForSequentialSolver(double                 DP_tolerance,
					 const Slic3r::Polygon &polygon,
					 Slic3r::Polygon       &decimated_polygon,
					 bool                   extra_safety);

void extend_PolygonConvexUnreachableZone(const SolverConfiguration          &solver_configuration,
					 const Slic3r::Polygon              &polygon,
					 const std::vector<Slic3r::Polygon> &extruder_polygons,
					 std::vector<Slic3r::Polygon>       &unreachable_polygons);

void extend_PolygonBoxUnreachableZone(const SolverConfiguration          &solver_configuration,
				      const Slic3r::Polygon              &polygon,
				      const std::vector<Slic3r::Polygon> &extruder_polygons,
				      std::vector<Slic3r::Polygon>       &unreachable_polygons);

void extend_PolygonBoxUnreachableZone(const SolverConfiguration          &solver_configuration,
				      const Slic3r::Polygon              &polygon,
				      const std::vector<Slic3r::Polygon> &extruder_polygons,
				      std::vector<Slic3r::Polygon>       &unreachable_polygons);

void prepare_ExtruderPolygons(const SolverConfiguration                  &solver_configuration,
			      const PrinterGeometry                      &printer_geometry,
			      const ObjectToPrint                        &object_to_print,
			      std::vector<Slic3r::Polygon>               &convex_level_polygons,
			      std::vector<Slic3r::Polygon>               &box_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			      bool                                        extra_safety);

// As prepare_ExtruderPolygons(). An object that it rejects because its unreachable zones leave
// SEQ_CLIPPER_MAX_COORDINATE where it is (ObjectOutOfRangeException) is prepared again moved by
// -calc_ObjectCenterShift(), a whole number of steps of the solver: exactly as that mesh translated
// by the shift, whose bounding box is centred on its origin within half a step. Returns the shift:
// zero for any other object, which is prepared exactly as by prepare_ExtruderPolygons().
ObjectShift prepare_ExtruderPolygonsAboutCenter(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object_to_print,
    std::vector<Slic3r::Polygon>& convex_level_polygons,
    std::vector<Slic3r::Polygon>& box_level_polygons,
    std::vector<std::vector<Slic3r::Polygon>>& extruder_convex_level_polygons,
    std::vector<std::vector<Slic3r::Polygon>>& extruder_box_level_polygons,
    bool extra_safety
);

void prepare_ObjectPolygons(const SolverConfiguration                        &solver_configuration,
			    const std::vector<Slic3r::Polygon>               &convex_level_polygons,
			    const std::vector<Slic3r::Polygon>               &box_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			    Slic3r::Polygon                                  &object_polygon,
			    std::vector<Slic3r::Polygon>                     &unreachable_polygons);        

void prepare_UnreachableZonePolygons(const SolverConfiguration                        &solver_configuration,
				     const Slic3r::Polygon                            &polygon,					
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
				     std::vector<Slic3r::Polygon>                     &unreachable_polygons);
    
void prepare_UnreachableZonePolygons(const SolverConfiguration                        &solver_configuration,
				     const std::vector<Slic3r::Polygon>               &convex_level_polygons,
				     const std::vector<Slic3r::Polygon>               &box_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
				     std::vector<Slic3r::Polygon>                     &unreachable_polygons);    

bool check_PolygonSizeFitToPlate(const SolverConfiguration &solver_configuration, const Slic3r::Polygon &polygon);
bool check_PolygonPositionWithinPlate(const SolverConfiguration &solver_configuration, coord_t x, coord_t y, const Slic3r::Polygon &polygon);
    
bool check_PolygonSizeFitToPlate(const SolverConfiguration &solver_configuration, coord_t scale_factor, const Slic3r::Polygon &polygon);    
bool check_PolygonPositionWithinPlate(const SolverConfiguration &solver_configuration, coord_t scale_factor, coord_t x, coord_t y, const Slic3r::Polygon &polygon);
    
/*----------------------------------------------------------------*/

bool check_PolygonConsumation(const std::vector<Slic3r::Polygon> &polygons, const std::vector<Slic3r::Polygon> &consumer_polygons);    
std::vector<std::vector<Slic3r::Polygon> > simplify_UnreachableZonePolygons(const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);
    
void glue_LowObjects(std::vector<SolvableObject> &solvable_ojects);


/*----------------------------------------------------------------*/

double calc_PolygonArea(const Slic3r::Polygon &polygon);

double calc_PolygonUnreachableZoneArea(const std::vector<Slic3r::Polygon> &unreachable_polygons);    
double calc_PolygonUnreachableZoneArea(const Slic3r::Polygon              &polygon,
				       const std::vector<Slic3r::Polygon> &unreachable_polygons);

double calc_PolygonArea(const std::vector<Slic3r::Polygon> &polygons);
double calc_PolygonArea(const std::vector<int>             &fixed,
			const std::vector<int>             &undecided,
			const std::vector<Slic3r::Polygon> &polygons);

double calc_PolygonUnreachableZoneArea(const std::vector<Slic3r::Polygon>               &polygons,
				       const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);


/*----------------------------------------------------------------*/

} // namespace Sequential


/*----------------------------------------------------------------*/

#endif /* __SEQ_PREPROCESS_HPP__ */
