#ifndef libslic3r_SequentialClearance_hpp_
#define libslic3r_SequentialClearance_hpp_

#include <vector>

#include "Slic3r/Domain/Polygon.hpp"

namespace Slic3r::Domain {
class Model;
class ModelInstance;
struct BedInstance;
struct ConfigPackFDM;
} // namespace Slic3r::Domain

namespace Slic3r {

/**
 * @brief The instances of @p bed in the order in which the G-code prints them with
 * complete_objects: the model objects in their order, then the instances of each object in their
 * order (see `sort_object_instances_by_model_order()`).
 *
 * Only the instances that the slicing of the bed prints are listed: the printable instances of
 * @p model that are placed on @p bed.
 *
 * This is the planned order, known before slicing. An instance whose slicing needs no extrusion
 * (no perimeters, infill or solid layers, nor supports) writes no G-code, so the exported G-code
 * starts its next instance earlier than this order; such an object is not a realistic print.
 */
std::vector<const Domain::ModelInstance*>
sequential_print_order(const Domain::Model& model, const Domain::BedInstance& bed);

/**
 * @brief What the clearance outline of sequential printing adds around an object.
 */
struct SequentialClearanceShape
{
    /**
     * @brief The nozzle-level slice of the gantry model of the printer, relative to the nozzle
     * (scaled). Empty when the printer has no gantry model.
     */
    std::vector<Domain::Polygon> nozzle_polygons;

    /**
     * @brief The plate of the printer as the solver sees it (scaled), with a gantry model.
     */
    Domain::Polygon plate;

    /**
     * @brief `extruder_clearance_radius` in millimetres, used when the printer has no gantry model.
     */
    double radius{0.};

    bool operator==(const SequentialClearanceShape& other) const = default;
};

/**
 * @brief The clearance shape of the printer of @p config, as the collision check of sequential
 * printing sees its extruder at the height of the nozzle.
 */
SequentialClearanceShape sequential_clearance_shape(const Domain::ConfigPackFDM& config);

/**
 * @brief The clearance shape seen from the other side: the nozzle slice turned by 180 degrees.
 *
 * The outline of @p shape around an object is where an object printed after it may not be. The
 * outline of the reversed shape around an object is where an object printed before it may not be.
 * Both are the same for the clearance radius.
 */
SequentialClearanceShape reversed_sequential_clearance_shape(const SequentialClearanceShape& shape);

/**
 * @brief The convex hull of the part of @p instance above the bed, as the collision check sees it
 * at the height of the nozzle (scaled).
 *
 * The hull is in the orientation of the bed, relative to the XY offset of the instance: moving
 * the instance in XY moves the hull without changing it.
 */
Domain::Polygon sequential_clearance_hull(const Domain::ModelInstance& instance);

/**
 * @brief The clearance outline around an object with the hull @p hull (see
 * sequential_clearance_hull()), in the coordinates of @p hull.
 *
 * - With a gantry model: the unreachable zone of the nozzle level that the collision check builds
 *   (Sequential::calc_NozzleUnreachableZone()): the hull decimated by the check, which grows it a
 *   little and replaces a hull decimated to three vertices by its bounding rectangle, swept by the
 *   nozzle slice. An object printed after this one conflicts with it when the decimated hull of
 *   that object overlaps the zone (see reversed_sequential_clearance_shape() for the objects
 *   printed before it).
 * - Otherwise: the hull grown by the clearance radius. Another object must stay out of it.
 *
 * Empty for an empty hull.
 */
Domain::Polygons
sequential_clearance_outline(const Domain::Polygon& hull, const SequentialClearanceShape& shape);

} // namespace Slic3r

#endif // libslic3r_SequentialClearance_hpp_
