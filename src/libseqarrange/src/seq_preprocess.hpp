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

// A coordinate in 64 bits, such as a scheduled position plus the shift of its object, which need
// not fit coord_t.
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

// The number of fixed directions of the envelope, see calc_PolygonSequentialEnvelope().
const int SEQ_POLYGON_ENVELOPE_DIRECTIONS = 64;
// The margin of the envelope beyond one growth step of the hull, in decimation tolerances: the
// tolerance, and the largest shift of the decimated polygon that the growth centers (half the
// tolerance in each axis, the tolerance / sqrt(2)).
const double SEQ_POLYGON_ENVELOPE_MARGIN = 1. + 0.70710678118654752;

// The directions and the half spans (radians) of the chords of calc_PolygonSequentialCutDepth(),
// and the band of the support line (units) within which points count as support points.
const int SEQ_POLYGON_CUT_DIRECTIONS = 64;
inline constexpr double SEQ_POLYGON_CUT_HALF_SPANS[] = {0.02, 0.035, 0.06, 0.1, 0.17, 0.3, 0.52, 0.9};
const double SEQ_POLYGON_CUT_SUPPORT_BAND = 50000.;
// The depth of a cut (units) below which it is rounding of the arithmetic, not a cut.
const double SEQ_POLYGON_CUT_DEPTH_NOISE = 10.;
// The most support points at each end of a span (the cost of the estimate is bounded by
// SEQ_POLYGON_CUT_DIRECTIONS * half spans * SEQ_POLYGON_CUT_CANDIDATES^2 chords, each with a
// bisection over the hull, and 2 * SEQ_POLYGON_CUT_DIRECTIONS * half spans scans of the points).
const size_t SEQ_POLYGON_CUT_CANDIDATES = 8;

// The work of calc_PolygonSequentialCutDepth(): the points visited by the scans for support points
// and the chords evaluated.
struct SequentialCutDepthWork
{
    size_t point_visits = 0;
    size_t chords       = 0;
};

// How deep the decimation may cut into the polygon, estimated from chords between its support
// points: in each of SEQ_POLYGON_CUT_DIRECTIONS directions and for each half span, the chord
// between the support points at the two ends of the span, and how far the polygon reaches beyond
// it. A depth up to the tolerance counts fully, a depth between once and twice the tolerance less
// and less, a deeper one (as across the corner of a box) not at all, as the decimation keeps such
// a point. The support points are all points within SEQ_POLYGON_CUT_SUPPORT_BAND of the support
// line, weighted by their distance from it, so that the depth changes continuously with every
// point, whether it is a vertex of the hull or not: a point that enters the hull by a unit adds a
// cut of a unit at most. Of more points within the band, the SEQ_POLYGON_CUT_CANDIDATES closest
// count, with their weights lowered by that of the next one, which keeps the depth continuous (up
// to more than SEQ_POLYGON_CUT_CANDIDATES points at exactly the same distance) and the work
// bounded: linear in the number of points, with a bounded number of chords.
double calc_PolygonSequentialCutDepth(
    double DP_tolerance,
    const Slic3r::Polygon& polygon,
    SequentialCutDepthWork* work = nullptr
);

// How far the envelope reaches beyond one growth step of the hull: SEQ_POLYGON_ENVELOPE_MARGIN
// decimation tolerances where calc_PolygonSequentialCutDepth() is at least half the tolerance (as
// for a round hull), none where it is zero, proportionally in between, so that it changes
// continuously with the points. For a square at the default tolerance (0.65 mm, full margin
// 1.11 mm): the full margin up to a side of about 1.55 mm, tapering (1.0 mm at 1.6 mm, 0.62 mm at
// 1.7 mm, 0.18 mm at 1.8 mm) to almost none at twice the tolerance times sqrt(2) (1.84 mm); above,
// at most 2 micrometers for some rectangles and rotations, and none from a side of about 2.5 mm.
double calc_PolygonSequentialEnvelopeMargin(double DP_tolerance, const Slic3r::Polygon& polygon);

// The polygon that the check of placed objects uses for an object polygon: the outer polygon of
// the support lines in SEQ_POLYGON_ENVELOPE_DIRECTIONS fixed directions of the convex hull of the
// polygon, grown by one step of the decimation growth about the center of its bounding box and by
// calc_PolygonSequentialEnvelopeMargin().
//
// The decimation (decimate_PolygonForSequentialSolver()) chooses its vertices by the
// Douglas-Peucker algorithm, which for a nearly round hull depends on float noise of the input: a
// noise of 1e-5 mm turns the decimated polygon and moves its edges by tenths of a millimeter. The
// envelope changes continuously with the vertices, so the check gives the same verdict under such
// noise, and it contains the decimated polygon of a nearly round hull: the growth of the
// decimation stops at the first step that contains the polygon, which is within the decimation
// tolerance of the decimated one, and the growth centers the decimated polygon, whose bounding box
// is within half the tolerance of that of the polygon in each axis.
// Returns the convex hull of a polygon beyond SEQ_POLYGON_DECIMATION_MAX_COORDINATE, as the
// decimation does.
Slic3r::Polygon calc_PolygonSequentialEnvelope(double DP_tolerance, const Slic3r::Polygon& polygon);

// The polygon of an object that the solver uses at a height. For the check of placed objects, the
// envelope (calc_PolygonSequentialEnvelope()), which contains the hull and changes continuously
// with its vertices, so that float noise of the input does not turn the verdict. It contains the
// decimated polygon of nearly round hulls, but not where the decimation reaches beyond it (ties of
// a symmetric hull, elongated tips, fewer than 4 vertices): that polygon jumps under noise, and
// the check is then less cautious than 2.9.7, which uses the decimated polygon. The check depends
// on the decimated polygon only through the range shift of the arrangement that it takes
// (calc_ArrangementShift()), by at most a whole step of the grid at the edge of the range.
// With extra safety (the arrangement), the decimation of the polygon grown until it contains the
// envelope and the decimated polygon, as before the check was reduced to the envelope, so that an
// arranged plate passes both the check and the decimated polygon.
// The references are the polygons whose conversion to the grid of the solver the solver polygons
// of the prepared polygon must contain (prepare_ObjectPolygonForSequentialSolver()): for the check,
// the polygon itself; for the arrangement, the hull of the envelope and the decimated polygon, the
// decimated polygon, the envelope and the polygon itself. Without a decimation precision, the polygon
// itself and no references.
void prepare_PolygonForSequentialSolver(
    const SolverConfiguration& solver_configuration,
    const Slic3r::Polygon& polygon,
    Slic3r::Polygon& prepared_polygon,
    std::vector<Slic3r::Polygon>& references,
    bool extra_safety
);
void prepare_PolygonForSequentialSolver(
    const SolverConfiguration& solver_configuration,
    const Slic3r::Polygon& polygon,
    Slic3r::Polygon& prepared_polygon,
    bool extra_safety
);

// The polygon that the solver receives for the points: the convex hull of the points truncated to
// its grid (toward zero), which contains every truncated point. Where the hull degenerates to a
// point or a line, which the solver would skip, the rectangle of the grid steps around the points,
// at least one step wide. Empty for no points.
Slic3r::Polygon convert_PointsForSequentialSolver(const Slic3r::Points &points);

// The polygon of an object for the solver: the conversion of the vertices of the polygon and of
// its references, so that it contains the conversion of every reference.
Slic3r::Polygon prepare_ObjectPolygonForSequentialSolver(const Slic3r::Polygon              &polygon,
							 const std::vector<Slic3r::Polygon> &references);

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
// With the references of every level, see prepare_PolygonForSequentialSolver().
void prepare_ExtruderPolygons(const SolverConfiguration                  &solver_configuration,
			      const PrinterGeometry                      &printer_geometry,
			      const ObjectToPrint                        &object_to_print,
			      std::vector<Slic3r::Polygon>               &convex_level_polygons,
			      std::vector<Slic3r::Polygon>               &box_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &convex_level_references,
			      std::vector<std::vector<Slic3r::Polygon> > &box_level_references,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			      std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			      bool                                        extra_safety);

// As prepare_ExtruderPolygons(). An object that it rejects because its unreachable zones leave
// SEQ_CLIPPER_MAX_COORDINATE where it is (ObjectOutOfRangeException) is prepared again moved by
// -calc_ObjectCenterShift(), a whole number of steps of the solver: exactly as that mesh translated
// by the shift, whose bounding box is centred on its origin within half a step. Without extra
// safety (the check), an object that the arrangement (with extra safety, larger polygons) gives to
// the solver moved is moved by the same shift, even if it is within the range where it is, so that
// the check and the arrangement take the same decision. Returns the shift: zero for any other
// object, which is prepared exactly as by prepare_ExtruderPolygons().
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
// With the references of every level, see prepare_PolygonForSequentialSolver().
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
);

void prepare_ObjectPolygons(const SolverConfiguration                        &solver_configuration,
			    const std::vector<Slic3r::Polygon>               &convex_level_polygons,
			    const std::vector<Slic3r::Polygon>               &box_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			    Slic3r::Polygon                                  &object_polygon,
			    std::vector<Slic3r::Polygon>                     &unreachable_polygons);        

// With the references of every level: the object polygon contains the conversion of the
// references of the first convex level, every zone the conversion of the zones of the references
// of its level with the same extruder polygon; the zones are one convex polygon per level and
// extruder polygon, in the coordinates of the solver, without the levels that others consume there.
void prepare_ObjectPolygons(const SolverConfiguration                        &solver_configuration,
			    const std::vector<Slic3r::Polygon>               &convex_level_polygons,
			    const std::vector<Slic3r::Polygon>               &box_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &convex_level_references,
			    const std::vector<std::vector<Slic3r::Polygon> > &box_level_references,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
			    const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
			    Slic3r::Polygon                                  &object_polygon,
			    std::vector<Slic3r::Polygon>                     &unreachable_polygons);

void prepare_UnreachableZonePolygons(const SolverConfiguration                        &solver_configuration,
				     const std::vector<Slic3r::Polygon>               &convex_level_polygons,
				     const std::vector<Slic3r::Polygon>               &box_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &convex_level_references,
				     const std::vector<std::vector<Slic3r::Polygon> > &box_level_references,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_convex_level_polygons,
				     const std::vector<std::vector<Slic3r::Polygon> > &extruder_box_level_polygons,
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
