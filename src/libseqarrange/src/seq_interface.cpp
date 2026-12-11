/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_interface.cpp
 *
 * Interface of the sequential printing SMT model for Prusa Slic3r
 */
/*================================================================*/

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

#include "seq_defs.hpp"

#include "seq_sequential.hpp"
#include "seq_preprocess.hpp"
#include "libseqarrange/seq_interface.hpp"


/*----------------------------------------------------------------*/

namespace Sequential
{


    

/*----------------------------------------------------------------*/

const int SEQ_OBJECT_GROUP_SIZE                   =  4;
const int SEQ_FIXED_OBJECT_GROUPING_LIMIT         = 64;
const int SEQ_SCHEDULING_TEMPORAL_SPREAD          = 16;

const int SEQ_BOUNDING_BOX_SIZE_OPTIMIZATION_STEP =  4;
const int SEQ_MINIMUM_BOUNDING_BOX_SIZE           = 16;

const int SEQ_MAX_REFINES                         =  2;


/*----------------------------------------------------------------*/
    
enum PrinterType
{
    SEQ_PRINTER_TYPE_UNDEFINED,
    SEQ_PRINTER_TYPE_PRUSA_MINI,    
    SEQ_PRINTER_TYPE_PRUSA_MK3S,
    SEQ_PRINTER_TYPE_PRUSA_MK4,
    SEQ_PRINTER_TYPE_PRUSA_XL
};
    
    
const int SEQ_PRUSA_MK3S_X_SIZE = 2500;
const int SEQ_PRUSA_MK3S_Y_SIZE = 2100;    
    
const coord_t SEQ_PRUSA_MK3S_NOZZLE_LEVEL   = 0;
const coord_t SEQ_PRUSA_MK3S_EXTRUDER_LEVEL = 2000000;
const coord_t SEQ_PRUSA_MK3S_HOSE_LEVEL     = 18000000;
const coord_t SEQ_PRUSA_MK3S_GANTRY_LEVEL   = 26000000;
  
const int SEQ_PRUSA_MK4_X_SIZE = 2500;
const int SEQ_PRUSA_MK4_Y_SIZE = 2100;    

const coord_t SEQ_PRUSA_MK4_NOZZLE_LEVEL   = 0;
const coord_t SEQ_PRUSA_MK4_EXTRUDER_LEVEL = 2000000;
const coord_t SEQ_PRUSA_MK4_HOSE_LEVEL     = 18000000;
const coord_t SEQ_PRUSA_MK4_GANTRY_LEVEL   = 26000000;

const int SEQ_PRUSA_XL_X_SIZE = 3600;
const int SEQ_PRUSA_XL_Y_SIZE = 3600;    
    
const coord_t SEQ_PRUSA_XL_NOZZLE_LEVEL   = 0;
const coord_t SEQ_PRUSA_XL_EXTRUDER_LEVEL = 2000000;
const coord_t SEQ_PRUSA_XL_HOSE_LEVEL     = 18000000;
const coord_t SEQ_PRUSA_XL_GANTRY_LEVEL   = 26000000;        


/*----------------------------------------------------------------*/
    
bool PrinterGeometry::convert_Geometry2PlateBounds(Slic3r::BoundingBox &plate_bounding_box, Slic3r::Polygon &plate_bounding_polygon) const
{
    BoundingBox plate_box = get_extents(plate);
    
    if (fabs(plate.area() - Slic3r::Biz::Algorithms::BoundingBox::to_polygon(plate_box).area()) > EPSILON)
    {
	for (unsigned int i = 0; i < plate.points.size(); ++i)
	{
	    plate_bounding_polygon.points.insert(plate_bounding_polygon.points.begin() + i, Point(plate.points[i].x() / SEQ_SLICER_SCALE_FACTOR,
												  plate.points[i].y() / SEQ_SLICER_SCALE_FACTOR));
	}
    Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(plate_bounding_polygon);
	return false;
    }
    else
    {	
	plate_bounding_box = BoundingBox({ plate_box.min.x() / SEQ_SLICER_SCALE_FACTOR, plate_box.min.y() / SEQ_SLICER_SCALE_FACTOR },
					 { plate_box.max.x() / SEQ_SLICER_SCALE_FACTOR, plate_box.max.y() / SEQ_SLICER_SCALE_FACTOR });

	return true;	
    }
}
    
    
/*----------------------------------------------------------------*/
    
SolverConfiguration::SolverConfiguration()
    : bounding_box_size_optimization_step(SEQ_BOUNDING_BOX_SIZE_OPTIMIZATION_STEP)
    , minimum_bounding_box_size(SEQ_MINIMUM_BOUNDING_BOX_SIZE)
    , max_refines(SEQ_MAX_REFINES)
    , object_group_size(SEQ_OBJECT_GROUP_SIZE)
    , fixed_object_grouping_limit(SEQ_FIXED_OBJECT_GROUPING_LIMIT)
    , temporal_spread(SEQ_SCHEDULING_TEMPORAL_SPREAD)
    , decimation_precision(SEQ_DECIMATION_PRECISION_LOW)
    , optimization_timeout(SEQ_Z3_SOLVER_TIMEOUT)
{
	/* nothing */
}


SolverConfiguration::SolverConfiguration(const PrinterGeometry &printer_geometry)
    : bounding_box_size_optimization_step(SEQ_BOUNDING_BOX_SIZE_OPTIMIZATION_STEP)
    , minimum_bounding_box_size(SEQ_MINIMUM_BOUNDING_BOX_SIZE)
    , max_refines(SEQ_MAX_REFINES)      
    , object_group_size(SEQ_OBJECT_GROUP_SIZE)
    , fixed_object_grouping_limit(SEQ_FIXED_OBJECT_GROUPING_LIMIT)
    , temporal_spread(SEQ_SCHEDULING_TEMPORAL_SPREAD)
    , decimation_precision(SEQ_DECIMATION_PRECISION_LOW)
    , optimization_timeout(SEQ_Z3_SOLVER_TIMEOUT)
{
    setup(printer_geometry);
}

    
double SolverConfiguration::convert_DecimationPrecision2Tolerance(DecimationPrecision decimation_precision)
{
    switch (decimation_precision)
    {
    case SEQ_DECIMATION_PRECISION_UNDEFINED:
    {
	return SEQ_DECIMATION_TOLERANCE_VALUE_UNDEFINED;	    
	break;
    }
    case SEQ_DECIMATION_PRECISION_LOW:
    {
	return SEQ_DECIMATION_TOLERANCE_VALUE_HIGH;
	break;
    }	
    case SEQ_DECIMATION_PRECISION_HIGH:
    {
	return SEQ_DECIMATION_TOLERANCE_VALUE_LOW;
	break;
    }
    default:
    {
	break;
    }
    }
    return SEQ_DECIMATION_TOLERANCE_VALUE_UNDEFINED;	
}

       
void SolverConfiguration::setup(const PrinterGeometry &printer_geometry)
{
    printer_geometry.convert_Geometry2PlateBounds(plate_bounding_box, plate_bounding_polygon);
}

    
void SolverConfiguration::set_DecimationPrecision(DecimationPrecision _decimation_precision)
{
    decimation_precision = _decimation_precision;
}

    
void SolverConfiguration::set_ObjectGroupSize(int _object_group_size)
{
    object_group_size = _object_group_size;
}
    
    
/*----------------------------------------------------------------*/


// An arranged coordinate of an object moved by whole steps of the solver, carried back by the shift
// in 64 bits; an object whose coordinate then leaves coord_t is out of the range of the solver.
static coord_t shift_Coordinate(const int object_id, const int64_t coordinate, const int64_t shift)
{
    const int64_t shifted = coordinate + shift;
    if (shifted < std::numeric_limits<coord_t>::min()
        || shifted > std::numeric_limits<coord_t>::max())
    {
        throw ObjectOutOfRangeException(object_id);
    }
    return coord_t(shifted);
}


bool check_ScheduledObjectsForSequentialPrintability(const SolverConfiguration         &solver_configuration,
						     const PrinterGeometry             &printer_geometry,
						     const std::vector<ObjectToPrint>  &objects_to_print,
						     const std::vector<ScheduledPlate> &scheduled_plates)
{
    if (check_ScheduledObjectsForSequentialConflict(solver_configuration,
						    printer_geometry,
						    objects_to_print,
						    scheduled_plates))
    {
	return false;
    }
    return true;
}
    

std::vector<Slic3r::Domain::Polygon> calc_NozzleUnreachableZone(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const Slic3r::Domain::Polygon& object_polygon
)
{
    if (object_polygon.points.empty()) {
        return {};
    }

    ObjectToPrint object_to_print;
    object_to_print.pgns_at_height.emplace_back(0, object_polygon);

    std::vector<Slic3r::Polygon> convex_level_polygons;
    std::vector<Slic3r::Polygon> box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> convex_level_references;
    std::vector<std::vector<Slic3r::Polygon>> box_level_references;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_box_level_polygons;

    // As check_ScheduledObjectsForSequentialConflict() prepares the objects.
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
        false
    );

    std::vector<Slic3r::Polygon> unreachable_polygons;
    prepare_UnreachableZonePolygons(
        solver_configuration,
        convex_level_polygons,
        box_level_polygons,
        convex_level_references,
        box_level_references,
        extruder_convex_level_polygons,
        extruder_box_level_polygons,
        unreachable_polygons
    );

    // Back from the coordinates of the check.
    for (Slic3r::Polygon& polygon : unreachable_polygons) {
        for (Point& point : polygon.points) {
            point *= SEQ_SLICER_SCALE_FACTOR;
        }
    }
    return unreachable_polygons;
}

std::optional<std::pair<int, int> > check_ScheduledObjectsForSequentialConflict(const SolverConfiguration         &solver_configuration,
										const PrinterGeometry             &printer_geometry,
										const std::vector<ObjectToPrint>  &objects_to_print,
										const std::vector<ScheduledPlate> &scheduled_plates)
{
    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;

    std::map<int, int> flat_index_map;
    // Objects out of the range where they are are checked about their center, at positions moved
    // along.
    std::vector<ObjectShift> shifts;

    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {
	std::vector<Slic3r::Polygon> convex_level_polygons;	    
	std::vector<Slic3r::Polygon> box_level_polygons;

	std::vector<std::vector<Slic3r::Polygon> > extruder_convex_level_polygons;	    
	std::vector<std::vector<Slic3r::Polygon> > extruder_box_level_polygons;	
	std::vector<std::vector<Slic3r::Polygon> > convex_level_references;
	std::vector<std::vector<Slic3r::Polygon> > box_level_references;
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;		

	flat_index_map[objects_to_print[i].id] = i;

	Polygon scale_down_object_polygon;

	shifts.push_back(prepare_ExtruderPolygonsAboutCenter(solver_configuration,
							     printer_geometry,
							     objects_to_print[i],
							     convex_level_polygons,
							     box_level_polygons,
							     convex_level_references,
							     box_level_references,
							     extruder_convex_level_polygons,
							     extruder_box_level_polygons,
							     false));

	prepare_ObjectPolygons(solver_configuration,
			       convex_level_polygons,
			       box_level_polygons,
			       convex_level_references,
			       box_level_references,
			       extruder_convex_level_polygons,
			       extruder_box_level_polygons,
			       scale_down_object_polygon,
			       scale_down_unreachable_polygons);
	
	unreachable_polygons.push_back(scale_down_unreachable_polygons);
	polygons.push_back(scale_down_object_polygon);       
    }
    
    for (const auto& scheduled_plate: scheduled_plates)
    {
	int time = SEQ_GROUND_PRESENCE_TIME;
	    
	std::vector<Slic3r::Polygon> plate_polygons;
	std::vector<std::vector<Slic3r::Polygon> > plate_unreachable_polygons;

	std::vector<Rational> dec_values_X;
	std::vector<Rational> dec_values_Y;
	std::vector<Rational> dec_values_T;
	
	for (const auto& scheduled_object: scheduled_plate.scheduled_objects)
	{   
	    const auto& flat_index = flat_index_map.find(scheduled_object.id)->second;

	    assert(!objects_to_print[flat_index].pgns_at_height.empty());

	    /*
	    if (!check_PolygonPositionWithinPlate(solver_configuration,
						  SEQ_SLICER_SCALE_FACTOR,
						  scheduled_object.x,
						  scheduled_object.y,
						  objects_to_print[flat_index].pgns_at_height[0].second))
	    {
                #ifdef SEQ_DEBUG
		{
		    printf("Object placed outside plate.\n");
		}
	        #endif
		return false;
	    }
	    */

	    plate_polygons.push_back(polygons[flat_index]);
	    plate_unreachable_polygons.push_back(unreachable_polygons[flat_index]);

	    // The scheduled position plus the shift of the object, exactly: any position in coord_t,
	    // such as one that the arrange returns, is checked, also when the sum leaves coord_t.
	    dec_values_X.push_back(scaleDown_CoordinateForSequentialSolver(
		int64_t{scheduled_object.x} + shifts[flat_index].x));
	    dec_values_Y.push_back(scaleDown_CoordinateForSequentialSolver(
		int64_t{scheduled_object.y} + shifts[flat_index].y));

	    time += 2 * solver_configuration.temporal_spread * solver_configuration.object_group_size;	    
	    dec_values_T.push_back(Rational(time));
	}

	#ifdef SEQ_DEBUG
	{
	    printf("Point check ...\n");
	}
	#endif       
	
	if (auto conflict = check_PointsOutsidePolygons(dec_values_X,
							dec_values_Y,
							dec_values_T,
							plate_polygons,
							plate_unreachable_polygons))
	{
	    return std::pair<int, int>(scheduled_plate.scheduled_objects[conflict.value().first].id, scheduled_plate.scheduled_objects[conflict.value().second].id);
	}
	#ifdef SEQ_DEBUG
	{
	    printf("Point check ... finished\n");
	}
	#endif 

	#ifdef SEQ_DEBUG
	{
	    printf("Line check ...\n");
	}
	#endif

	if (auto conflict = check_PolygonLineIntersections(dec_values_X,
							    dec_values_Y,
							    dec_values_T,
							    plate_polygons,
							    plate_unreachable_polygons))
	{
	    return std::pair<int, int>(scheduled_plate.scheduled_objects[conflict.value().first].id, scheduled_plate.scheduled_objects[conflict.value().second].id);
	}
	#ifdef SEQ_DEBUG
	{
	    printf("Line check ... finished\n");
	}
	#endif
    }
    #ifdef SEQ_DEBUG
    {
	printf("Seems to be printable (you can try physically).\n");
    }
    #endif
    
    return {};    
}


/*----------------------------------------------------------------*/

std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
							       const PrinterGeometry            &printer_geometry,
							       const std::vector<ObjectToPrint> &objects_to_print,
							       std::function<void(int)>          progress_callback)
{
    std::vector<ScheduledPlate> scheduled_plates;

    schedule_ObjectsForSequentialPrint(solver_configuration,
				       printer_geometry,
				       objects_to_print,
				       scheduled_plates,
				       progress_callback);
    return scheduled_plates;
}


bool is_scheduled(int i, const std::vector<int> &decided_polygons)
{
    for (unsigned int j = 0; j < decided_polygons.size(); ++j)
    {
	if (decided_polygons[j] == i)
	{
	    return true;
	}
    }
    return false;
}

// Places an object alone on a plate, centred, if it fits the plate by its own polygons. An object
// alone needs no clearance to other objects, so neither the margin nor the growth of the polygons
// of the arrangement apply to it. Its polygons are checked as the check prepares them, the range of
// the unreachable zones included: an object out of the range where it is is checked about its
// center. Returns false if the object does not fit; rethrows ObjectOutOfRangeException, with the id
// of the object, when it is out of the range about its center too, or when its position, carried
// back from there, leaves coord_t.
bool place_ObjectAloneOnPlate(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object_to_print,
    ScheduledPlate& scheduled_plate
)
{
    std::vector<Slic3r::Polygon> convex_level_polygons;
    std::vector<Slic3r::Polygon> box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_box_level_polygons;
    try {
        // As the check prepares it: an object far from its origin about its center.
        prepare_ExtruderPolygonsAboutCenter(
            solver_configuration,
            printer_geometry,
            object_to_print,
            convex_level_polygons,
            box_level_polygons,
            extruder_convex_level_polygons,
            extruder_box_level_polygons,
            false
        );
    } catch (const ObjectOutOfRangeException&) {
        // Out of the range even about its center: reported for the object, as when it is checked.
        throw;
    } catch (const ObjectTooLargeException&) {
        return false;
    }

    // The box of the polygons at all heights, centred on the box of the plate. In 64 bits: an
    // object far from its origin is placed at a position far from the plate, which may leave
    // coord_t.
    bool empty    = true;
    int64_t min_x = 0, min_y = 0, max_x = 0, max_y = 0;
    for (const auto& [height, polygon] : object_to_print.pgns_at_height) {
        for (const Point& point : polygon.points) {
            min_x = empty ? point.x() : std::min(min_x, int64_t{point.x()});
            min_y = empty ? point.y() : std::min(min_y, int64_t{point.y()});
            max_x = empty ? point.x() : std::max(max_x, int64_t{point.x()});
            max_y = empty ? point.y() : std::max(max_y, int64_t{point.y()});
            empty = false;
        }
    }
    const BoundingBox plate_box = get_extents(printer_geometry.plate);
    if (empty
        || max_x - min_x > int64_t{plate_box.max.x()} - plate_box.min.x()
        || max_y - min_y > int64_t{plate_box.max.y()} - plate_box.min.y())
    {
        return false;
    }
    const int64_t left =
        plate_box.min.x() + (int64_t{plate_box.max.x()} - plate_box.min.x() - (max_x - min_x)) / 2;
    const int64_t bottom =
        plate_box.min.y() + (int64_t{plate_box.max.y()} - plate_box.min.y() - (max_y - min_y)) / 2;
    const coord_t x = shift_Coordinate(object_to_print.id, left, -min_x);
    const coord_t y = shift_Coordinate(object_to_print.id, bottom, -min_y);

    // The plate, a rectangle or not, contains the corners of the box of the object (within the
    // box of the plate, so in coord_t).
    for (const Point& corner :
         {Point(coord_t(left), coord_t(bottom)),
          Point(coord_t(left + (max_x - min_x)), coord_t(bottom)),
          Point(coord_t(left + (max_x - min_x)), coord_t(bottom + (max_y - min_y))),
          Point(coord_t(left), coord_t(bottom + (max_y - min_y)))})
    {
        if (!Slic3r::Biz::Algorithms::Polygon::contains(printer_geometry.plate, corner, true)) {
            return false;
        }
    }
    scheduled_plate.scheduled_objects.push_back(ScheduledObject(object_to_print.id, x, y));
    return true;
}

bool check_ObjectFitsSharedPlate(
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
        // As the arrangement prepares it: an object far from its origin about its center.
        prepare_ExtruderPolygonsAboutCenter(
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
        return false;
    }
    return true;
}

void schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
					const PrinterGeometry            &printer_geometry,
					const std::vector<ObjectToPrint> &objects_to_print,
					std::vector<ScheduledPlate>      &scheduled_plates,
					std::function<void(int)>          progress_callback)
{
    #ifdef PROFILE
    clock_t start, finish;
    start = clock();	
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Sequential scheduling/arranging ...\n");
    }
    #endif

    std::map<int, int> original_index_map;
    std::vector<SolvableObject> solvable_objects;
    // Objects out of the range where they are are arranged about their center, by the id of the
    // object.
    std::map<int, ObjectShift> shifts;

    #ifdef SEQ_DEBUG
    {
	printf("  Preparing objects ...\n");
    }
    #endif
    
    // The objects that fit the plate only alone, each on a plate of its own after the others.
    std::vector<ScheduledPlate> alone_plates;

    // A chain of glued objects (each glued to the next) stays contiguous in the order of printing:
    // either all of it goes to the solver, or all of it goes alone, on consecutive plates.
    for (unsigned int first = 0; first < objects_to_print.size(); )
    {
	unsigned int last = first;
	while (last + 1 < objects_to_print.size() && objects_to_print[last].glued_to_next)
	{
	    ++last;
	}
	std::vector<std::optional<SolvableObject> > chain_objects;

	for (unsigned int i = first; i <= last; ++i)
	{
	    std::vector<Slic3r::Polygon> convex_level_polygons;	    
	    std::vector<Slic3r::Polygon> box_level_polygons;

	    std::vector<std::vector<Slic3r::Polygon> > extruder_convex_level_polygons;	    
	    std::vector<std::vector<Slic3r::Polygon> > extruder_box_level_polygons;	
	    std::vector<std::vector<Slic3r::Polygon> > convex_level_references;
	    std::vector<std::vector<Slic3r::Polygon> > box_level_references;

	    try
	    {
		shifts[objects_to_print[i].id] = prepare_ExtruderPolygonsAboutCenter(solver_configuration,
										     printer_geometry,
										     objects_to_print[i],
										     convex_level_polygons,
										     box_level_polygons,
										     convex_level_references,
										     box_level_references,
										     extruder_convex_level_polygons,
										     extruder_box_level_polygons,
										     true);
	    }
	    catch (const ObjectTooLargeException &)
	    {
		// Too large for the arrangement, or out of the range even about its center (with the
		// growth of the arrangement): it may still fit alone, which tells which.
		chain_objects.push_back(std::nullopt);
		continue;
	    }
	    SolvableObject solvable_object;

	    prepare_ObjectPolygons(solver_configuration,
				   convex_level_polygons,
				   box_level_polygons,
				   convex_level_references,
				   box_level_references,
				   extruder_convex_level_polygons,
				   extruder_box_level_polygons,
				   solvable_object.polygon,
				   solvable_object.unreachable_polygons);

	    solvable_object.id = objects_to_print[i].id;
	    solvable_object.lepox_to_next = objects_to_print[i].glued_to_next;

	    chain_objects.push_back(solvable_object);
	}
	if (std::find(chain_objects.begin(), chain_objects.end(), std::nullopt) == chain_objects.end())
	{
	    for (const std::optional<SolvableObject> &solvable_object : chain_objects)
	    {
		original_index_map[solvable_objects.size()] = solvable_object->id;
		solvable_objects.push_back(*solvable_object);
	    }
	}
	else
	{
	    // An object of the chain is too large for the polygons of the arrangement: the whole chain
	    // goes alone, so that it stays contiguous. The other objects of the chain fit alone too
	    // (their own polygons are within those of the arrangement), unless the plate is not a
	    // rectangle.
	    for (unsigned int i = first; i <= last; ++i)
	    {
		ScheduledPlate alone_plate;
		if (!place_ObjectAloneOnPlate(solver_configuration, printer_geometry, objects_to_print[i], alone_plate))
		{
		    throw ObjectTooLargeException("OBJECT TOO LARGE");
		}
		alone_plates.push_back(alone_plate);
	    }
	}
	first = last + 1;
    }

    std::vector<int> remaining_polygons;
    std::vector<int> decided_polygons;

    std::vector<Rational> poly_positions_X;
    std::vector<Rational> poly_positions_Y;
    std::vector<Rational> times_T;

    #ifdef SEQ_DEBUG
    {
	printf("  Preparing objects ... finished\n");
    }
    #endif

    int progress_object_phases_done = 0;
    int progress_object_phases_total = SEQ_MAKE_EXTRA_PROGRESS((objects_to_print.size() * SEQ_PROGRESS_PHASES_PER_OBJECT));

    bool trans_bed_lepox = false;
    
    while (!solvable_objects.empty())
    {
	ScheduledPlate scheduled_plate;
		
	decided_polygons.clear();
	remaining_polygons.clear();

	#ifdef SEQ_DEBUG
	{
	    printf("  Object scheduling/arranging ...\n");
	}
	#endif
	
	bool optimized;

	optimized = optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
										       poly_positions_X,
										       poly_positions_Y,
										       times_T,
										       solvable_objects,
										       trans_bed_lepox,
										       decided_polygons,
										       remaining_polygons,
										       progress_object_phases_done,
										       progress_object_phases_total,
										       progress_callback);
	
	#ifdef SEQ_DEBUG
	{
	    printf("  Object scheduling/arranging ... finished\n");
	}
	#endif
	
	if (optimized)
	{	
	    #ifdef SEQ_DEBUG
	    {	    
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [ID:%d,RID:%d] x:%.3f, y:%.3f (t:%.3f)\n",
			   original_index_map[decided_polygons[i]],
			   decided_polygons[i],
			   poly_positions_X[decided_polygons[i]].as_double(),
			   poly_positions_Y[decided_polygons[i]].as_double(),
			   times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  ID:%d\n", original_index_map[remaining_polygons[i]]);
		}
	    }
	    #endif

	    bool split = false;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		if (solvable_objects[i].lepox_to_next && !is_scheduled(i + 1, decided_polygons))
		{
		    split = true;
		    break;
		}
	    }
	    if (split)
	    {
		trans_bed_lepox = true;
		#ifdef SEQ_DEBUG
		{
		    printf("Lopoxed group split, implies trans-bed lepox\n");
		}
		#endif
	    }
	    else
	    {
		trans_bed_lepox = false;
	    }
	    std::map<double, int> scheduled_polygons;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {		
		scheduled_polygons.insert(std::pair<double, int>(times_T[decided_polygons[i]].as_double(), decided_polygons[i]));
	    }

	    for (const auto& scheduled_polygon: scheduled_polygons)
	    {
		// In 64 bits: the position of an object moved by its shift can leave coord_t, while the
		// position moved back fits it.
		int64_t X, Y;
		
		scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
					  poly_positions_Y[scheduled_polygon.second],
					  X,
					  Y);
		const auto& original_index = original_index_map.find(scheduled_polygon.second);
		const ObjectShift& shift = shifts[original_index->second];

		scheduled_plate.scheduled_objects.push_back(ScheduledObject(
		    original_index->second,
		    shift_Coordinate(original_index->second, X, -shift.x),
		    shift_Coordinate(original_index->second, Y, -shift.y)));
	    }
	}
	else
	{
	    #ifdef SEQ_DEBUG
	    {	    	    
		printf("Polygon sequential schedule optimization FAILED.\n");
	    }
	    #endif

	    throw std::runtime_error("COMPLETE SCHEDULING FAILURE (UNABLE TO SCHEDULE EVEN SINGLE OBJECT)");
	}
	#ifdef PROFILE
	{
	    finish = clock();
	}
	#endif
	
        #ifdef PROFILE
	{	    
	    printf("Intermediate CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif

	std::vector<SolvableObject> next_solvable_objects;

	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_solvable_objects.push_back(solvable_objects[remaining_polygons[i]]);	    	    
	}	
	solvable_objects = next_solvable_objects;

	std::map<int, int> next_original_index_map;

	for (unsigned int index = 0; index < solvable_objects.size(); ++index)
	{
	    next_original_index_map[index] = original_index_map[remaining_polygons[index]];
	}
	original_index_map = next_original_index_map;

	scheduled_plates.push_back(scheduled_plate);
    }
    scheduled_plates.insert(scheduled_plates.end(), alone_plates.begin(), alone_plates.end());

    progress_callback(SEQ_PROGRESS_RANGE);

    #ifdef PROFILE
    {
	finish = clock();
    }
    #endif

    #ifdef SEQ_DEBUG
    {	    
	printf("Sequential scheduling/arranging ... finished\n");
    }
    #endif
    
    #ifdef PROFILE
    {
	printf("Total CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif   
}

    
/*----------------------------------------------------------------*/
            
int schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
				       const std::vector<ObjectToPrint> &objects_to_print,
				       std::vector<ScheduledPlate>      &scheduled_plates,
				       std::function<void(int)>          progress_callback)
{
    #ifdef PROFILE
    clock_t start, finish;
    start = clock();	
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Sequential scheduling/arranging ...\n");
    }
    #endif

    PrinterType printer_type = SEQ_PRINTER_TYPE_PRUSA_MK3S;

    std::vector<SolvableObject> solvable_objects;
    std::map<int, int> original_index_map;    

    #ifdef SEQ_DEBUG
    {
	printf("  Preparing objects ...\n");
    }
    #endif
    
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {
	Polygon nozzle_polygon;
	std::vector<Polygon> nozzle_references, extruder_references, hose_references, gantry_references;
	Polygon extruder_polygon;
	Polygon hose_polygon;
	Polygon gantry_polygon;

	original_index_map[i] = objects_to_print[i].id;
	
	for (unsigned int j = 0; j < objects_to_print[i].pgns_at_height.size(); ++j)
	{
	    coord_t height = objects_to_print[i].pgns_at_height[j].first;

	    if (!objects_to_print[i].pgns_at_height[j].second.points.empty())
	    {
		Polygon decimated_polygon;
		std::vector<Polygon> decimated_references;

		if (solver_configuration.decimation_precision != SEQ_DECIMATION_PRECISION_UNDEFINED)
		{
		    prepare_PolygonForSequentialSolver(solver_configuration,
						       objects_to_print[i].pgns_at_height[j].second,
						       decimated_polygon,
						       decimated_references,
						       true);
		}
		else
		{
		    decimated_polygon = objects_to_print[i].pgns_at_height[j].second;
            Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(decimated_polygon);
		}
		if (!check_PolygonSizeFitToPlate(solver_configuration, SEQ_SLICER_SCALE_FACTOR, decimated_polygon))
		{
		    #ifdef SEQ_DEBUG
		    {
			printf("Object too large to fit onto plate [ID:%d RID:%d].\n", original_index_map[i], i);
		    }
		    #endif		    
		    return -1;
		}		

		switch (printer_type)
		{
		case SEQ_PRINTER_TYPE_PRUSA_MK3S:
		{
		    switch (height)
		    {
		    case SEQ_PRUSA_MK3S_NOZZLE_LEVEL:    // nozzle
		    {
			nozzle_polygon = decimated_polygon;		    
			nozzle_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_MK3S_EXTRUDER_LEVEL:  // extruder
		    {
			extruder_polygon = decimated_polygon;		    		    
			extruder_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_MK3S_HOSE_LEVEL:      // hose
		    {
			hose_polygon = decimated_polygon;		    		    		    
			hose_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_MK3S_GANTRY_LEVEL:    // gantry
		    {
			gantry_polygon = decimated_polygon;
			gantry_references = decimated_references;
			break;
		    }
		    default:
		    {
			throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
			break;
		    }
		    }
		    break;
		}
		case SEQ_PRINTER_TYPE_PRUSA_MK4:
		{
		    switch (height)
		    {
		    case SEQ_PRUSA_MK4_NOZZLE_LEVEL:    // nozzle
		    {
			nozzle_polygon = decimated_polygon;		    
			nozzle_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_MK4_EXTRUDER_LEVEL:  // extruder
		    {
			extruder_polygon = decimated_polygon;		    		    
			extruder_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_MK4_HOSE_LEVEL:      // hose
		    {
			hose_polygon = decimated_polygon;		    		    		    
			hose_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_MK4_GANTRY_LEVEL:    // gantry
		    {
			gantry_polygon = decimated_polygon;
			gantry_references = decimated_references;
			break;
		    }
		    default:
		    {
			throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
			break;
		    }
		    }
		    break;
		}	       
		case SEQ_PRINTER_TYPE_PRUSA_XL:
		{
		    switch (height)
		    {
		    case SEQ_PRUSA_XL_NOZZLE_LEVEL:    // nozzle
		    {
			nozzle_polygon = decimated_polygon;		    
			nozzle_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_XL_EXTRUDER_LEVEL:  // extruder
		    {
			extruder_polygon = decimated_polygon;		    		    
			extruder_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_XL_HOSE_LEVEL:      // hose (no hose in XL)
		    {
			hose_polygon = decimated_polygon;		    		    		    
			hose_references = decimated_references;
			break;
		    }
		    case SEQ_PRUSA_XL_GANTRY_LEVEL:    // gantry
		    {
			gantry_polygon = decimated_polygon;
			gantry_references = decimated_references;
			break;
		    }
		    default:
		    {
			throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
			break;
		    }
		    }
		    break;
		}	      
		default:
		{
		    throw std::runtime_error("UNSUPPORTED PRINTER TYPE");		    
		    break;		    
		}
		}
	    }
	}
	SolvableObject solvable_object;
	
	solvable_object.polygon = prepare_ObjectPolygonForSequentialSolver(nozzle_polygon, nozzle_references);

	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(nozzle_polygon);
	convex_level_polygons.push_back(extruder_polygon);	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(hose_polygon);
	box_level_polygons.push_back(gantry_polygon);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;

	switch (printer_type)
	{
	case SEQ_PRINTER_TYPE_PRUSA_MK3S:
	{
	    prepare_UnreachableZonePolygons(solver_configuration,
					    convex_level_polygons,
					    box_level_polygons,
					    {nozzle_references, extruder_references},
					    {hose_references, gantry_references},
					    SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
					    SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
					    solvable_object.unreachable_polygons);
	    break;
	}
	case SEQ_PRINTER_TYPE_PRUSA_MK4:
	{
	    prepare_UnreachableZonePolygons(solver_configuration,
					    convex_level_polygons,
					    box_level_polygons,
					    {nozzle_references, extruder_references},
					    {hose_references, gantry_references},
					    SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK4,
					    SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK4,
					    solvable_object.unreachable_polygons);					    
	    break;
	}
	case SEQ_PRINTER_TYPE_PRUSA_XL:
	{
	    prepare_UnreachableZonePolygons(solver_configuration,
					    convex_level_polygons,
					    box_level_polygons,
					    {nozzle_references, extruder_references},
					    {hose_references, gantry_references},
					    SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_XL,
					    SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_XL,
					    solvable_object.unreachable_polygons);
	    break;
	}
	default:
	{
	    throw std::runtime_error("UNSUPPORTED PRINTER TYPE");		    
	    break;
	}	
	}
	
	solvable_object.id = objects_to_print[i].id;
	solvable_object.lepox_to_next = objects_to_print[i].glued_to_next;

	solvable_objects.push_back(solvable_object);
    }

    std::vector<int> remaining_polygons;
    std::vector<int> decided_polygons;

    /*
    for (unsigned int index = 0; index < solvable_objects.size(); ++index)
    {
	polygon_index_map.push_back(index);
    }
    */
    
    std::vector<Rational> poly_positions_X;
    std::vector<Rational> poly_positions_Y;
    std::vector<Rational> times_T;

    #ifdef SEQ_DEBUG
    {
	printf("  Preparing objects ... finished\n");
    }
    #endif

    int progress_object_phases_done = 0;
    int progress_object_phases_total = SEQ_MAKE_EXTRA_PROGRESS((objects_to_print.size() * SEQ_PROGRESS_PHASES_PER_OBJECT));

    bool trans_bed_lepox = false;

    do
    {
	ScheduledPlate scheduled_plate;
		
	decided_polygons.clear();
	remaining_polygons.clear();

	#ifdef SEQ_DEBUG
	{
	    printf("  Object scheduling/arranging ...\n");
	}
	#endif
	
	bool optimized;
	
	optimized = optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
										       poly_positions_X,
										       poly_positions_Y,
										       times_T,
										       solvable_objects,
										       trans_bed_lepox,
										       decided_polygons,
										       remaining_polygons,
										       progress_object_phases_done,
										       progress_object_phases_total,
										       progress_callback);	
	
	#ifdef SEQ_DEBUG
	{
	    printf("  Object scheduling/arranging ... finished\n");
	}
	#endif
	
	if (optimized)
	{
	    #ifdef SEQ_DEBUG
	    {	    
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [ID:%d,RID:%d] x:%.3f, y:%.3f (t:%.3f)\n",
			   original_index_map[decided_polygons[i]],
			   decided_polygons[i],
			   poly_positions_X[decided_polygons[i]].as_double(),
			   poly_positions_Y[decided_polygons[i]].as_double(),
			   times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  ID:%d\n", original_index_map[remaining_polygons[i]]);
		}
	    }
	    #endif

	    bool split = false;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		if (solvable_objects[i].lepox_to_next && !is_scheduled(i + 1, decided_polygons))
		{
		    split = true;
		    break;
		}
	    }
	    if (split)
	    {
		trans_bed_lepox = true;
		#ifdef SEQ_DEBUG
		{
		    printf("Lopoxed group split, implies trans-bed lepox\n");
		}
		#endif
	    }
	    else
	    {
		trans_bed_lepox = false;
	    }
	    std::map<double, int> scheduled_polygons;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		scheduled_polygons.insert(std::pair<double, int>(times_T[decided_polygons[i]].as_double(), decided_polygons[i]));
	    }

	    for (const auto& scheduled_polygon: scheduled_polygons)
	    {
		coord_t X, Y;
		
		scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
					  poly_positions_Y[scheduled_polygon.second],
					  X,
					  Y);
		const auto& original_index = original_index_map.find(scheduled_polygon.second);

		scheduled_plate.scheduled_objects.push_back(ScheduledObject(original_index->second, X, Y));
	    }
	}
	else
	{
	    #ifdef SEQ_DEBUG
	    {	    	    
		printf("Polygon sequential schedule optimization FAILED.\n");
	    }
	    #endif
	    return -2;
	}
	#ifdef PROFILE
	{
	    finish = clock();
	}
	#endif
	
        #ifdef PROFILE
	{	    
	    printf("Intermediate CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif

	std::vector<SolvableObject> next_solvable_objects;

	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_solvable_objects.push_back(solvable_objects[i]);
	}	
	solvable_objects = next_solvable_objects;
	std::map<int, int> next_original_index_map;

	for (unsigned int index = 0; index < solvable_objects.size(); ++index)
	{
	    next_original_index_map[index] = original_index_map[remaining_polygons[index]];
	}
	original_index_map = next_original_index_map;

	scheduled_plates.push_back(scheduled_plate);
    }
    while (!remaining_polygons.empty());

    progress_callback(SEQ_PROGRESS_RANGE);    

    #ifdef PROFILE
    {
	finish = clock();
    }
    #endif

    #ifdef SEQ_DEBUG
    {	    
	printf("Sequential scheduling/arranging ... finished\n");
    }
    #endif
    
    #ifdef PROFILE
    {
	printf("Total CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    
    return 0;
}


void setup_ExtruderUnreachableZones(const SolverConfiguration                 &solver_configuration,
				   std::vector<std::vector<Slic3r::Polygon> > &convex_unreachable_zones,
				   std::vector<std::vector<Slic3r::Polygon> > &box_unreachable_zones)
{
    PrinterType printer_type = SEQ_PRINTER_TYPE_PRUSA_MK3S;
	
    switch (printer_type)
    {
    case SEQ_PRINTER_TYPE_PRUSA_MK3S:
    {
	convex_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S;
	box_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S;	
	break;
    }
    case SEQ_PRINTER_TYPE_PRUSA_MK4:
    {
	convex_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK4;
	box_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK4;		
	break;
    }
    case SEQ_PRINTER_TYPE_PRUSA_XL:
    {
	convex_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_XL;
	box_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_XL;			
	break;
    }        
    default:
    {
	throw std::runtime_error("UNSUPPORTED PRINTER TYPE");		    
	break;		    
    }
    }
}


int schedule_ObjectsForSequentialPrint(const SolverConfiguration                        &solver_configuration,
				       const std::vector<ObjectToPrint>                 &objects_to_print,
				       const std::vector<std::vector<Slic3r::Polygon> > &convex_unreachable_zones,
				       const std::vector<std::vector<Slic3r::Polygon> > &box_unreachable_zones,
				       std::vector<ScheduledPlate>                      &scheduled_plates,
				       std::function<void(int)>                          progress_callback)
{
    #ifdef PROFILE
    clock_t start, finish;
    start = clock();	
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Sequential scheduling/arranging ...\n");
    }
    #endif

    std::vector<SolvableObject> solvable_objects;
    std::map<int, int> original_index_map;

    #ifdef SEQ_DEBUG
    {
	printf("  Preparing objects ...\n");
    }
    #endif
    
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {	
	Polygon nozzle_polygon;
	std::vector<Polygon> nozzle_references, extruder_references, hose_references, gantry_references;
	Polygon extruder_polygon;
	Polygon hose_polygon;
	Polygon gantry_polygon;

	original_index_map[i] = objects_to_print[i].id;

	int ht = 0;
	
	for (unsigned int j = 0; j < objects_to_print[i].pgns_at_height.size(); ++j)
	{
	    if (!objects_to_print[i].pgns_at_height[j].second.points.empty())
	    {
		Polygon decimated_polygon;
		std::vector<Polygon> decimated_references;

		if (solver_configuration.decimation_precision != SEQ_DECIMATION_PRECISION_UNDEFINED)
		{
		    prepare_PolygonForSequentialSolver(solver_configuration,
						       objects_to_print[i].pgns_at_height[j].second,
						       decimated_polygon,
						       decimated_references,
						       true);
		}
		else
		{
		    decimated_polygon = objects_to_print[i].pgns_at_height[j].second;
            Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(decimated_polygon);
		}
		
		if (!check_PolygonSizeFitToPlate(solver_configuration, SEQ_SLICER_SCALE_FACTOR, decimated_polygon))
		{
		    #ifdef SEQ_DEBUG
		    {
			printf("Object too large to fit onto plate [ID:%d RID:%d].\n", original_index_map[i], i);
		    }
		    #endif
		    return -1;
		}		
		
		switch (ht)
		{
		case 0:    // nozzle
		{
		    nozzle_polygon = decimated_polygon;		    
		    nozzle_references = decimated_references;
		    break;
		}
		case 1:    // extruder
		{
		    extruder_polygon = decimated_polygon;		    		    
		    extruder_references = decimated_references;
		    break;
		}
		case 2:    // hose
		{
		    hose_polygon = decimated_polygon;		    		    		    
		    hose_references = decimated_references;
		    break;
		}
		case 3:    // gantry
		{
		    gantry_polygon = decimated_polygon;
		    gantry_references = decimated_references;
		    break;
		}
		default:
		{
		    throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
		    break;
		}
		}
	    }
	    ++ht;
	}
	SolvableObject solvable_object;
	
	solvable_object.polygon = prepare_ObjectPolygonForSequentialSolver(nozzle_polygon, nozzle_references);

	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(nozzle_polygon);	
	convex_level_polygons.push_back(extruder_polygon);
	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(hose_polygon);
	box_level_polygons.push_back(gantry_polygon);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;

	prepare_UnreachableZonePolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       {nozzle_references, extruder_references},
				       {hose_references, gantry_references},
				       convex_unreachable_zones,
				       box_unreachable_zones,
				       solvable_object.unreachable_polygons);

	solvable_object.id = objects_to_print[i].id;	
	solvable_object.lepox_to_next = objects_to_print[i].glued_to_next;

	solvable_objects.push_back(solvable_object);
    }

    std::vector<int> remaining_polygons;
    std::vector<int> decided_polygons;
    
    std::vector<Rational> poly_positions_X;
    std::vector<Rational> poly_positions_Y;
    std::vector<Rational> times_T;

    #ifdef SEQ_DEBUG
    {
	printf("  Preparing objects ... finished\n");
    }
    #endif

    int progress_object_phases_done = 0;
    int progress_object_phases_total = SEQ_MAKE_EXTRA_PROGRESS((objects_to_print.size() * SEQ_PROGRESS_PHASES_PER_OBJECT));

    bool trans_bed_lepox = false;
    
    do
    {
	ScheduledPlate scheduled_plate;
		
	decided_polygons.clear();
	remaining_polygons.clear();

	#ifdef SEQ_DEBUG
	{
	    printf("  Object scheduling/arranging ...\n");
	}
	#endif
	
	bool optimized;
	
	optimized = optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
										       poly_positions_X,
										       poly_positions_Y,
										       times_T,
										       solvable_objects,
										       trans_bed_lepox,
										       decided_polygons,
										       remaining_polygons,
										       progress_object_phases_done,
										       progress_object_phases_total,
										       progress_callback);	

	
	#ifdef SEQ_DEBUG
	{
	    printf("  Object scheduling/arranging ... finished\n");
	}
	#endif
	
	if (optimized)
	{
	    #ifdef SEQ_DEBUG
	    {	    
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [ID:%d,RID:%d] x:%.3f, y:%.3f (t:%.3f)\n",
			   original_index_map[decided_polygons[i]],
			   decided_polygons[i],
			   poly_positions_X[decided_polygons[i]].as_double(),
			   poly_positions_Y[decided_polygons[i]].as_double(),
			   times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  ID:%d\n", original_index_map[remaining_polygons[i]]);
		}
	    }
	    #endif

	    bool split = false;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		if (solvable_objects[i].lepox_to_next && !is_scheduled(i + 1, decided_polygons))
		{
		    split = true;
		    break;
		}
	    }
	    if (split)
	    {
		trans_bed_lepox = true;
		#ifdef SEQ_DEBUG
		{
		    printf("Lopoxed group split, implies trans-bed lepox\n");
		}
		#endif		
	    }
	    else
	    {
		trans_bed_lepox = false;
	    }
	    std::map<double, int> scheduled_polygons;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		scheduled_polygons.insert(std::pair<double, int>(times_T[decided_polygons[i]].as_double(), decided_polygons[i]));
	    }

	    for (const auto& scheduled_polygon: scheduled_polygons)
	    {
		coord_t X, Y;
		
		scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
					  poly_positions_Y[scheduled_polygon.second],
					  X,
					  Y);
		const auto& original_index = original_index_map.find(scheduled_polygon.second);

		scheduled_plate.scheduled_objects.push_back(ScheduledObject(original_index->second, X, Y));
	    }
	}
	else
	{
	    #ifdef SEQ_DEBUG
	    {	    	    
		printf("Polygon sequential schedule optimization FAILED.\n");
	    }
	    #endif
	    return -2;
	}
	#ifdef PROFILE
	{
	    finish = clock();
	}
	#endif
	
        #ifdef PROFILE
	{	    
	    printf("Intermediate CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif

	std::vector<SolvableObject> next_solvable_objects;
	
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_solvable_objects.push_back(solvable_objects[i]);
	}	
	solvable_objects = next_solvable_objects;
	std::map<int, int> next_original_index_map;

	for (unsigned int index = 0; index < solvable_objects.size(); ++index)
	{
	    next_original_index_map[index] = original_index_map[remaining_polygons[index]];
	}
	original_index_map = next_original_index_map;

	scheduled_plates.push_back(scheduled_plate);
    }
    while (!remaining_polygons.empty());

    progress_callback(SEQ_PROGRESS_RANGE);    

    #ifdef PROFILE
    {
	finish = clock();
    }
    #endif

    #ifdef SEQ_DEBUG
    {	    
	printf("Sequential scheduling/arranging ... finished\n");
    }
    #endif
    
    #ifdef PROFILE
    {
	printf("Total CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    
    return 0;    
}

/*----------------------------------------------------------------*/

} // namespace Sequential
