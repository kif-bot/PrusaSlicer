#ifndef libslic3r_SequentialClearance_hpp_
#define libslic3r_SequentialClearance_hpp_

#include <cstddef>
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
 * @brief A slice of the gantry model of the printer above the level of the nozzle, as the
 * collision check of sequential printing uses it.
 */
struct SequentialGantrySlice
{
    /**
     * @brief The height of the slice above the nozzle (scaled).
     */
    Domain::coord_t height{0};

    /**
     * @brief A box that moves along an axis (gantry, carriage, ceiling): the check sweeps the
     * bounding box of the object by the bounding box of each polygon. Otherwise a convex part of
     * the extruder, swept by the polygons themselves.
     */
    bool box{false};

    /**
     * @brief The polygons of the slice, relative to the nozzle (scaled).
     */
    std::vector<Domain::Polygon> polygons;

    bool operator==(const SequentialGantrySlice& other) const = default;
};

/**
 * @brief What the clearance outline of sequential printing adds around an object.
 */
struct SequentialClearanceShape
{
    /**
     * @brief The nozzle-level slice of the extruder, relative to the nozzle (scaled): of the
     * gantry model of the printer, or the nozzle of the generic model of the check when the
     * printer has none.
     */
    std::vector<Domain::Polygon> nozzle_polygons;

    /**
     * @brief The box slices of the generic model of the check close to the nozzle, which the
     * outline adds to the zone of the nozzle: the box of the clearance radius at 1 mm. The check
     * sweeps the bounding box of the part of the object above the height of the slice by the box.
     * Empty when the printer has a gantry model.
     */
    std::vector<SequentialGantrySlice> nozzle_boxes;

    /**
     * @brief The plate of the printer as the solver sees it (scaled).
     */
    Domain::Polygon plate;

    /**
     * @brief The slices of the gantry model above the nozzle level, from the lowest one, that
     * the plater draws (see sequential_clearance_shape()). When the printer has no gantry model,
     * the gantry box of the generic model of the check at `extruder_clearance_height`.
     */
    std::vector<SequentialGantrySlice> higher_slices;

    /**
     * @brief A clearance radius in millimetres, drawn as a round offset of the hull when the
     * shape has no nozzle polygons. `extruder_clearance_radius` of the printer, informative only
     * for a printer shape, whose nozzle boxes hold the radius.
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
 * The higher slices are kept as they are.
 *
 * The outline of @p shape around an object is where an object printed after it may not be. The
 * outline of the reversed shape around an object is where an object printed before it may not be.
 * Both are the same for a nozzle slice symmetric about its centre; with nozzle boxes they differ.
 *
 * The nozzle boxes become nozzle polygons, turned: the check sweeps the bounding box of the object
 * printed before by the box, so the hull of the object printed after it, swept by the box, is where
 * that bounding box may not be. This is exact for an object printed before whose part above the
 * box is its bounding rectangle at the nozzle level, such as a box; around another shape, the
 * corners of its bounding box reach further than its hull.
 */
SequentialClearanceShape reversed_sequential_clearance_shape(const SequentialClearanceShape& shape);

/**
 * @brief The convex hull of the part of @p instance above @p height over the bed, as the
 * collision check sees it at the slice of the extruder at that height (scaled). By default the
 * height of the nozzle.
 *
 * The hull is in the orientation of the bed, relative to the XY offset of the instance: moving
 * the instance in XY moves the hull without changing it. Empty when the instance does not reach
 * @p height. A tip or an edge of the instance exactly at @p height gives its 1 or 2 points, as
 * sequential_outline_above().
 */
Domain::Polygon
sequential_clearance_hull(const Domain::ModelInstance& instance, Domain::coord_t height = 0);

/**
 * @brief sequential_clearance_hull() at each of @p heights, from one pass over the mesh.
 *
 * Each hull is the hull of the points of sequential_clearance_hull() at its height (the vertices
 * at or above the height and the crossings of the edges with it), but each vertex is sorted in the
 * hull of one band of heights only, so the cost is about that of one hull, not one per height.
 *
 * It is equal to sequential_clearance_hull(): both are the hull of all these points, or the points
 * themselves when they have no hull (a tip or an edge exactly at the height).
 *
 * @param heights Scaled, in any order: the hulls are in the same order.
 * @param range_size 0: the triangles are split into ranges as TBB decides. Otherwise ranges of at
 * most this many triangles, so that tests can cover ranges with fewer than three distinct points.
 */
std::vector<Domain::Polygon> sequential_clearance_hulls(
    const Domain::ModelInstance& instance,
    const std::vector<Domain::coord_t>& heights,
    std::size_t range_size = 0
);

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
 * - Otherwise: the hull grown by the clearance radius (a hull of 1 or 2 points as an open path,
 *   see offset_sequential_outline()). Another object must stay out of it.
 *
 * The nozzle boxes of @p shape are not part of it: they need the hull of the object above their
 * height (see the outline of an instance below).
 *
 * Empty for an empty hull.
 */
Domain::Polygons
sequential_clearance_outline(const Domain::Polygon& hull, const SequentialClearanceShape& shape);

/**
 * @brief The clearance outline around @p instance, relative to its XY offset: the outline of its
 * hull at the nozzle level (see above) and the zone of each nozzle box of @p shape around its hull
 * above the height of the box (see sequential_gantry_zone()), as the check builds them. For a
 * printer without a gantry model, this is the whole zone of the check at the nozzle level: the
 * bounding box of the object widened by the clearance radius, and the nozzle around the object.
 *
 * Empty when the instance has no hull, and when a zone leaves the range of the coordinates (see
 * the outline of a hull above).
 */
Domain::Polygons sequential_clearance_outline(
    const Domain::ModelInstance& instance,
    const SequentialClearanceShape& shape
);

/**
 * @brief The zone of the slice @p slice of the gantry model around an object whose part above the
 * height of the slice has the hull @p hull (see sequential_clearance_hull()), in the coordinates
 * of @p hull, as the collision check builds it.
 *
 * The hull is decimated as the check decimates it and swept by the polygons of the slice (by their
 * bounding boxes for a box slice). An object printed after this one conflicts with it when the
 * decimated hull of that object at the height of the nozzle overlaps the zone: while that object
 * is printed, this part of the extruder or gantry passes over the printed object.
 *
 * @param plate The plate of the printer as the solver sees it (SequentialClearanceShape::plate).
 * @return Empty for an empty hull (an object that does not reach the slice), and for a hull that the
 * check rejects as too large: the check then reports that instead of a conflict.
 */
Domain::Polygons sequential_gantry_zone(
    const Domain::Polygon& hull,
    const SequentialGantrySlice& slice,
    const Domain::Polygon& plate
);

} // namespace Slic3r

#endif // libslic3r_SequentialClearance_hpp_
