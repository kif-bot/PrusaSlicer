#ifndef libslic3r_SequentialArrange_hpp_
#define libslic3r_SequentialArrange_hpp_

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Slic3r/Domain/Point.hpp"
#include "libseqarrange/seq_interface.hpp"

namespace Slic3r::Domain {
class Model;
class ModelInstance;
struct ConfigPackFDM;
} // namespace Slic3r::Domain

namespace Slic3r {

/**
 * @brief The extruder and gantry of the printer of @p config as seen by the sequential printing
 * solver, as the collision check of the slicing uses it (see SequentialPrint.hpp).
 */
Sequential::PrinterGeometry sequential_printer_geometry(const Domain::ConfigPackFDM& config);

/**
 * @brief The collision check of the slicing (see SequentialPrint.hpp) for the extruder and gantry
 * @p printer_geometry: the printable instances of @p model, a model of one bed with bed-relative
 * offsets, printed in the order of the model.
 * @return The names of the object hit and of the object printed, nothing without a collision.
 * @throws std::exception When the check cannot be done, e.g. for an object larger than the bed.
 */
std::optional<std::pair<std::string, std::string>> check_sequential_conflict(
    const Domain::Model& model,
    const Sequential::PrinterGeometry& printer_geometry
);

enum class SequentialArrangeStatus
{
    Done,
    Canceled,
    // An object does not fit on the bed (with the allowed rotations).
    ObjectTooLarge,
    // An object is out of the range of coordinates of the solver
    // (Sequential::ObjectOutOfRangeException), even if it fits on the bed: with the extruder and
    // gantry it is larger than that range, or its position on the bed, relative to the origin of
    // its mesh, cannot be represented there. See
    // SequentialArrangeResult::out_of_range_instance_id.
    ObjectOutOfRange,
    // The solver placed an object outside the contour of a custom bed, which it sees as the
    // bounding rectangle of the contour.
    OutsideBed,
    // The solver failed, see SequentialArrangeResult::error.
    Failed
};

/**
 * @brief Where sequential arrange put one instance.
 */
struct SequentialArrangePlacement
{
    // Id of the ModelInstance.
    std::size_t instance_id{};
    // Index of the bed in the result, the first bed is 0.
    std::size_t bed{};
    // Offset of the instance in X and Y relative to the origin of the bed, in millimetres.
    Domain::Vec2d position{Domain::Vec2d::Zero()};
    // Rotation around Z to add to the instance, in radians, see
    // SequentialArrangeOptions::allow_rotations.
    double rotation{0.};
};

struct SequentialArrangeOptions
{
    // An object that does not fit on the bed as it is may be rotated around Z to fit. Objects
    // that fit are not rotated. Fitting means that an object can share a bed with other objects:
    // an object that fits only alone on a bed as it is, but can share one when rotated, is
    // rotated. That makes sharing possible, but the arrange may still put it on a bed of its own.
    // An object far from the origin of its mesh fits only if its position fits the range of the
    // coordinates wherever on the bed it goes; otherwise it may be rotated so that it does. Without
    // rotations, such an object is reported as SequentialArrangeStatus::ObjectOutOfRange when the
    // solver puts it where its position leaves that range.
    bool allow_rotations{false};
    // Minimal distance between the objects, in millimetres, on top of what the extruder needs.
    double spacing{0.};
    // Minimal distance of the objects from the edge of the bed, in millimetres.
    double bed_margin{0.};
    // Contour of the bed in bed coordinates, in millimetres. When set, every object must lie
    // inside it, otherwise the result is SequentialArrangeStatus::OutsideBed.
    std::vector<Domain::Vec2d> bed_contour;
};

struct SequentialArrangeResult
{
    SequentialArrangeStatus status{SequentialArrangeStatus::Done};
    // The printable instances in the order in which they are printed, bed by bed.
    std::vector<SequentialArrangePlacement> placements;
    // Number of beds the instances need.
    std::size_t bed_count{};
    // Message of the solver when it failed.
    std::string error;
    // With SequentialArrangeStatus::ObjectOutOfRange, the id of the ModelInstance out of the
    // range.
    std::optional<std::size_t> out_of_range_instance_id;
};

/**
 * @brief The input of sequential_arrange(): the printable instances of @p instances as objects for
 * the solver.
 *
 * The instances of one ModelObject are glued together in the order of the object, so they stay
 * together in the print order (and on one bed when they fit). The objects are sorted by the id of
 * their first instance, so the result does not depend on the order of @p instances.
 *
 * @throws Sequential::ObjectOutOfRangeException With the id of the instance whose mesh, relative to
 * its origin, does not fit the range of the coordinates, see sequential_objects_to_print().
 */
std::vector<Sequential::ObjectToPrint> sequential_arrange_input(
    const std::vector<const Domain::ModelInstance*>& instances,
    const Sequential::PrinterGeometry& printer_geometry
);

/**
 * @brief Arranges @p objects for sequential printing (complete_objects): positions on the bed and
 * print order, such that the extruder and gantry of @p printer_geometry never hit an already
 * printed object. Objects that do not fit go to further beds.
 *
 * Nothing is modified, the caller applies the result. Safe to call from a worker thread.
 *
 * @param objects The output of sequential_arrange_input().
 * @param options Rotations, spacing and the bed contour to respect.
 * @param progress Called with the progress in percent.
 * @param canceled Polled during the arrange, the arrange stops when it returns true.
 */
SequentialArrangeResult sequential_arrange(
    const std::vector<Sequential::ObjectToPrint>& objects,
    const Sequential::PrinterGeometry& printer_geometry,
    const SequentialArrangeOptions& options,
    const std::function<void(int)>& progress,
    const std::function<bool()>& canceled
);

} // namespace Slic3r

#endif // libslic3r_SequentialArrange_hpp_
