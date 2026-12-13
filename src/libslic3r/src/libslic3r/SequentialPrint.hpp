#ifndef libslic3r_SequentialPrint_hpp_
#define libslic3r_SequentialPrint_hpp_

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Domain/Polygon.hpp"
#include "Slic3r/Domain/TriangleMesh.hpp"
#include "libseqarrange/seq_interface.hpp"
#include "libslic3r/SequentialArrange.hpp"

namespace Slic3r::Domain {
class Model;
class ModelInstance;
} // namespace Slic3r::Domain

namespace Slic3r {

class PrintConfigView;

/**
 * @brief The extruder and gantry of the printer as seen by the sequential printing solver.
 *
 * The geometry comes from `data/printer_gantries/geometries.json` in the resources. An entry is
 * matched by the `printer_model` of the configuration first, then by its regular expression on
 * `printer_notes` (profiles derived from 2.x). Without a match, the extruder is modelled by
 * `extruder_clearance_radius` and `extruder_clearance_height`.
 */
Sequential::PrinterGeometry sequential_printer_geometry(const PrintConfigView& config);

/**
 * @brief The polygons of the nozzle-level slice of the gantry model of the printer: the lowest
 * convex slice of the matching entry of `data/printer_gantries/geometries.json`, relative to the
 * nozzle, in millimetres scaled as the solver uses them.
 *
 * The entry is matched as in sequential_printer_geometry(). Empty when no entry matches (the
 * printer has no gantry model) or when the data cannot be read.
 */
std::vector<Domain::Polygon> sequential_gantry_nozzle_polygons(
    const std::string& printer_model,
    const std::string& printer_notes
);

/**
 * @brief Whether the printer has a gantry model: an entry of
 * `data/printer_gantries/geometries.json` with slices, matched as in sequential_printer_geometry().
 * Without one, the check uses its generic model of `extruder_clearance_radius` and
 * `extruder_clearance_height`.
 */
bool sequential_printer_has_gantry_model(
    const std::string& printer_model,
    const std::string& printer_notes
);

/**
 * @brief The height of the gantry box that sequential_printer_geometry() puts over the whole bed
 * for a printer without a gantry model, from its `extruder_clearance_height` in millimetres,
 * scaled as the solver uses it.
 */
Domain::coord_t sequential_generic_gantry_height(double clearance_height);

/**
 * @brief The outline of the sequential check from the points of an object above an extruder slice
 * height: their convex hull.
 *
 * Fewer than 3 distinct points have no convex hull: a tip or an edge of the object that lies
 * exactly at the height. The outline is then those points (1 or 2, sorted), so that the check
 * keeps a clearance around them as around any other outline instead of dropping them. Empty only
 * for no points.
 */
Domain::Polygon sequential_outline(Domain::Points points);

/**
 * @brief The outline of the sequential check of a mesh, transformed by @p transform, above @p z:
 * its_convex_hull_2d_above(), or the points it has no hull for, as sequential_outline().
 *
 * Empty only when no point of the mesh is at or above @p z.
 */
Domain::Polygon sequential_outline_above(
    const indexed_triangle_set& its,
    const Domain::Transform3f& transform,
    float z
);

/**
 * @brief @p outline (see sequential_outline()) grown by @p delta, as offset() grows a polygon.
 *
 * An outline of 1 or 2 points is grown as an open path, which offset() drops as a closed polygon:
 * a disk or a stadium for @p join_type jtRound, otherwise the square or rectangle around them.
 * Empty for an empty outline or a @p delta that is not positive.
 */
Domain::Polygons offset_sequential_outline(
    const Domain::Polygon& outline,
    float delta,
    ClipperLib::JoinType join_type = Biz::Algorithms::ClipperUtils::DefaultJoinType,
    double limit                   = Biz::Algorithms::ClipperUtils::DefaultMiterLimit
);

/**
 * @brief The printable instances of @p model as objects for the sequential printing solver,
 * in the order in which they are printed (object order, then instance order).
 *
 * The id of each object is the id of its ModelInstance. Instances of one ModelObject are glued
 * together, so the solver keeps them in one block. Throws as the overload below.
 */
std::vector<Sequential::ObjectToPrint> sequential_objects_to_print(
    const Domain::Model& model,
    const Sequential::PrinterGeometry& printer_geometry
);

/**
 * @brief @p instances as objects for the sequential printing solver, in the same order.
 *
 * Unprintable instances are skipped. An instance is glued to the next one when both belong to the
 * same ModelObject, so the instances of an object should be next to each other in @p instances.
 *
 * @throws Sequential::ObjectOutOfRangeException With the id of an instance whose mesh, transformed
 * without the offset (relative to its origin), or whose height does not fit coord_t when scaled.
 */
std::vector<Sequential::ObjectToPrint> sequential_objects_to_print(
    const std::vector<const Domain::ModelInstance*>& instances,
    const Sequential::PrinterGeometry& printer_geometry
);

/**
 * @brief The name of the ModelObject of the instance of @p model whose id is @p instance_id, as
 * the ids of sequential_objects_to_print(); empty when no instance has that id.
 */
std::string sequential_object_name(const Domain::Model& model, int instance_id);

/**
 * @brief Checks whether the extruder hits an already printed object when the printable instances
 * of @p model are printed one after another, in the order of the model, at their current position.
 *
 * @p model is the model of one bed with offsets relative to that bed, as `Print::model()`.
 * @return The names of the objects in conflict: the first one is hit while the second one is
 * printed. Nothing when the instances can be printed sequentially.
 * @throws std::exception When the check cannot be done, e.g. for an object larger than the bed
 * (`Sequential::ObjectTooLargeException`), or for an object out of the range of the check
 * (`Sequential::ObjectOutOfRangeException`): with the extruder and gantry it is larger than that
 * range, or its offset or its mesh relative to its origin does not fit it.
 */
std::optional<std::pair<std::string, std::string>>
check_sequential_conflict(const Domain::Model& model, const PrintConfigView& config);

} // namespace Slic3r

#endif // libslic3r_SequentialPrint_hpp_
