/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2024
 * Company: Prusa Research
 *
 * File:    seq_interface.hpp
 *
 * Interface of the sequential printing SMT model for Prusa Slic3r
 */
/*================================================================*/

#ifndef __SEQ_INTERFACE_HPP__
#define __SEQ_INTERFACE_HPP__


/*----------------------------------------------------------------*/

#include <cstdint>

#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Domain/BoundingBox.hpp"
#include "Slic3r/Domain/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"

/*----------------------------------------------------------------*/

using namespace Slic3r;


/*----------------------------------------------------------------*/

namespace Sequential
{
    class ObjectTooLargeException : public std::runtime_error { public: explicit ObjectTooLargeException(const std::string& msg) : std::runtime_error(msg) {}};

// The largest absolute coordinate that the bundled Clipper accepts in its 32-bit mode (the range
// test of its clipper.cpp), so that the coordinates and their differences fit 32 bits. The
// unreachable zones of an object (its polygon plus the extruder slices), and the outlines built
// like them, stay within it; otherwise the object is rejected as too large.
const int64_t SEQ_CLIPPER_MAX_COORDINATE = int64_t{65536} * 16383;

// An object rejected because its unreachable zones leave SEQ_CLIPPER_MAX_COORDINATE. The check
// and the arrange then translate the object by a whole number of steps of the solver to about its
// origin, and throw it only when the zones leave the range there too (the object with the extruder
// slices is larger than the range, even when it fits the plate) or when a coordinate moved by that
// translation leaves coord_t. object_id is the id of its ObjectToPrint.
class ObjectOutOfRangeException : public ObjectTooLargeException
{
public:
    explicit ObjectOutOfRangeException(const int object_id) :
        ObjectTooLargeException("OBJECT OUT OF RANGE"),
        object_id(object_id)
    {}

    int object_id;
};


    
/*----------------------------------------------------------------*/
    
struct PrinterGeometry
{
    // must be convex; for best performance a rectangle is recommended
    Slic3r::Domain::Polygon plate;

    // at least height 0 (corresponding to nozzle) must be present in convex_heights
    std::set<Slic3r::Domain::coord_t> convex_heights;
    std::set<Slic3r::Domain::coord_t> box_heights;

    // <height, polygons at given height>, at least one polygon must be present for height 0
    std::map<Slic3r::Domain::coord_t, std::vector<Slic3r::Domain::Polygon> > extruder_slices;

    bool convert_Geometry2PlateBounds(Slic3r::BoundingBox &plate_bounding_box, Slic3r::Domain::Polygon &plate_bounding_polygon) const;
};

    
/*----------------------------------------------------------------*/

enum DecimationPrecision
{
    SEQ_DECIMATION_PRECISION_UNDEFINED,
    SEQ_DECIMATION_PRECISION_LOW,
    SEQ_DECIMATION_PRECISION_HIGH    
};
    

/*----------------------------------------------------------------*/    
    
struct SolverConfiguration
{
    SolverConfiguration();
    SolverConfiguration(const PrinterGeometry &printer_geometry);
    
    void set_DecimationPrecision(DecimationPrecision decimation_precision);
    void set_ObjectGroupSize(int object_group_size);

    void setup(const PrinterGeometry &printer_geometry);

    static double convert_DecimationPrecision2Tolerance(DecimationPrecision decimation_precision);

    int bounding_box_size_optimization_step;
    int minimum_bounding_box_size;
    
    Slic3r::BoundingBox plate_bounding_box;
    Slic3r::Domain::Polygon plate_bounding_polygon;
    
    int max_refines;
    
    int object_group_size;
    int fixed_object_grouping_limit;    
    int temporal_spread;

    DecimationPrecision decimation_precision;   
    std::string optimization_timeout;    
};

    
/*----------------------------------------------------------------*/
    
struct ObjectToPrint
{
    int id = 0;
    bool glued_to_next = false; /* the next object must be scheduled right after this object */ 
    Slic3r::Domain::coord_t total_height = 0;
    std::vector<std::pair<Slic3r::Domain::coord_t, Slic3r::Domain::Polygon>> pgns_at_height;
};


struct ScheduledObject {
    ScheduledObject(int _id, Slic3r::Domain::coord_t _x, Slic3r::Domain::coord_t _y)
	: id(_id)
	, x(_x)
	, y(_y) { /* */ }
    
    int id = 0;
    Slic3r::Domain::coord_t x, y;
};


struct ScheduledPlate {
    std::vector<ScheduledObject> scheduled_objects;
};


/*----------------------------------------------------------------*/
/*
  This is the recommended interface for checking sequential printability.

  Returns true if objects are sequentially printable according to their
  ordering in the input vector and the arrangement on the plate specified
  by the schedule. Printable means that the extruder never hits printed
  objects during printing. Otherwise returns false.

  Please see the corresponding example of usage (seq_test_interface.cpp)

  Throws as check_ScheduledObjectsForSequentialConflict().
*/

bool check_ScheduledObjectsForSequentialPrintability(const SolverConfiguration         &solver_configuration,
						     const PrinterGeometry             &printer_geometry,
						     const std::vector<ObjectToPrint>  &objects_to_print,
						     const std::vector<ScheduledPlate> &scheduled_plates);

/*
  This is a variant of the interface for checking sequential printability.

  If not sequentially printable returns a pair of object IDs that are in conflict,
  that is, when the second object is printed the extruder will collide with the
  first object. The returned conflict is not necessarily the first collision to
  occur when printing the object according to the given input schedule.

  An object out of the range of the coordinates where it is (see
  ObjectOutOfRangeException) is checked about its center, at its scheduled
  position moved along, in the same way as schedule_ObjectsForSequentialPrint()
  decides to arrange it so. Any scheduled position in coord_t is checked
  exactly. Throws ObjectTooLargeException when an object does not fit the
  plate by its own polygons, and ObjectOutOfRangeException with the id of the
  object when it is out of the range about its center too, or when a vertex
  moved there leaves coord_t.
 */
std::optional<std::pair<int, int> > check_ScheduledObjectsForSequentialConflict(const SolverConfiguration         &solver_configuration,
										const PrinterGeometry             &printer_geometry,
										const std::vector<ObjectToPrint>  &objects_to_print,
										const std::vector<ScheduledPlate> &scheduled_plates);


/*
  The unreachable zone of the nozzle level (height 0) of an object, as
  check_ScheduledObjectsForSequentialConflict() builds it: the polygon of the
  object is decimated as there (grown to contain it, a polygon decimated to
  three vertices replaced by its bounding rectangle) and swept by each
  extruder polygon of the height 0. An object printed after this one conflicts
  with it when its decimated polygon overlaps the zone.
  The zone is in the coordinates of object_polygon (scaled), at the precision
  of the check (SEQ_SLICER_SCALE_FACTOR); empty for an empty polygon.
  Throws ObjectTooLargeException when the object does not fit the plate, and
  ObjectOutOfRangeException when its zone is out of SEQ_CLIPPER_MAX_COORDINATE.
  Unlike the check, it does not move an object far from its origin to its
  center, as the zone is returned in the coordinates of object_polygon.
*/
std::vector<Slic3r::Domain::Polygon> calc_NozzleUnreachableZone(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const Slic3r::Domain::Polygon& object_polygon
);

    
/*----------------------------------------------------------------*/
/*
  This is the recommended interface for sequential scheduling/arranging.

  Please see the corresponding example of usage (seq_test_interface.cpp)

  Note: The function should succeed except the case when there is an
  object that does not fit on the plate and in the case when the solver
  is unable to scedule even single object on the plate. The latter case
  is detected by timeout and should not normally happen. These failures
  are reported via exceptions.

  An object that fits the plate by its own polygons, but not with the
  clearance and growth of the polygons of the arrangement, is placed
  alone on a plate of its own, centred, after the other plates. A chain
  of glued objects of which any object fits only alone goes alone in
  that way as a whole, an object per plate, on consecutive plates; it is
  too large if one of its objects does not fit alone.

  An object out of the range where it is is arranged, alone or not, about
  its center (see ObjectOutOfRangeException); one that is out of the range
  there too even without the growth of the arrangement, or whose position
  leaves coord_t, throws ObjectOutOfRangeException with its id.

  The trans_bed_glue parameter should be set to false when scheduling
  all objects. If only objects on a separate bed are scheduled, then
  trans_bed_glue should be set to true when there is an object on the
  previous bed that is temporally glued to the first scheduled object.
  In such a case, the first object will be scheduled as first temporally.
*/

std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
							       const PrinterGeometry            &printer_geometry,
							       const std::vector<ObjectToPrint> &objects_to_print,
							       std::function<void(int)>          progress_callback = [](int progress){});
    
void schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
					const PrinterGeometry            &printer_geometry,
					const std::vector<ObjectToPrint> &objects_to_print,
					std::vector<ScheduledPlate>      &scheduled_plates,
					std::function<void(int)>          progress_callback = [](int progress){});

/*
  Whether the object fits the plate with the clearance and growth of the
  polygons of the arrangement, its unreachable zones within the range of
  the coordinates (about its center if it is out of the range where it
  is), so that it can share a plate with other objects: then
  schedule_ObjectsForSequentialPrint() gives it to the solver. It places
  an object that does not, but fits by its own polygons, alone on a
  plate.
*/
bool check_ObjectFitsSharedPlate(const SolverConfiguration &solver_configuration,
				 const PrinterGeometry     &printer_geometry,
				 const ObjectToPrint       &object_to_print);
    
    
/*----------------------------------------------------------------*/
/*
  The following interface is for more internal use.

  The overloads below model the printer by a fixed printer type instead of
  a PrinterGeometry. They return -1 when an object does not fit the plate,
  and throw ObjectTooLargeException when the unreachable zone of an object
  at any level (its polygon plus the extruder polygons of the level) leaves
  SEQ_CLIPPER_MAX_COORDINATE; they do not move such an object to its
  center.
 */

int schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
				       const std::vector<ObjectToPrint> &objects_to_print,
				       std::vector<ScheduledPlate>      &scheduled_plates,
				       std::function<void(int)>          progress_callback = [](int progress){});

void setup_ExtruderUnreachableZones(const SolverConfiguration                  &solver_configuration,
				    std::vector<std::vector<Slic3r::Domain::Polygon> > &convex_unreachable_zones,
				    std::vector<std::vector<Slic3r::Domain::Polygon> > &box_unreachable_zones);

int schedule_ObjectsForSequentialPrint(const SolverConfiguration                        &solver_configuration,
				       const std::vector<ObjectToPrint>                 &objects_to_print,
				       const std::vector<std::vector<Slic3r::Domain::Polygon> > &convex_unreachable_zones,
				       const std::vector<std::vector<Slic3r::Domain::Polygon> > &box_unreachable_zones,
				       std::vector<ScheduledPlate>                      &scheduled_plates,
				       std::function<void(int)>                          progress_callback = [](int progress){});

    
/*----------------------------------------------------------------*/

} // namespace Sequential


/*----------------------------------------------------------------*/

#endif /* __SEQ_INTERFACE_HPP__ */
