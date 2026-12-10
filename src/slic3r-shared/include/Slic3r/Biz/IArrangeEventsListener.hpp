#pragma once

#include <string>

#include "Slic3r/Domain/ElementRef.hpp"
#include "Slic3r/Domain/SelectionId.hpp"
namespace Slic3r::Biz {

/**
 * @brief Why a sequential arrange (complete_objects) was not applied.
 */
enum class SequentialArrangeError
{
    // Arrange of selected beds: an arranged object also has instances on other beds of the
    // printer, or on no bed.
    InstancesOnOtherBeds,
    // Arrange of selected beds: the result splits the instances of an object between beds.
    ScattersObject,
    // An object does not fit on the bed.
    ObjectTooLarge,
    // An object with the extruder and gantry, or its position relative to the origin of its mesh,
    // exceeds the range of coordinates of the solver.
    ObjectOutOfRange,
    // An object would not lie inside the contour of a custom bed.
    OutsideBed,
    // The new print order would change the order of the objects on a bed of another printer,
    // where some of the arranged objects are printed too.
    OtherPrinterOrder,
    // The solver failed.
    Failed
};

class IArrangeEventsListener
{
public:
    virtual void
    on_elements_not_arranged(Domain::SelectionId project_id, const Domain::ElementRefs& elements)
    {}

    virtual void on_fatal_arrange_error(Domain::SelectionId project_id)
    {}

    /**
     * @brief A sequential arrange was not applied, the model is unchanged.
     */
    virtual void
    on_sequential_arrange_failed(Domain::SelectionId project_id, SequentialArrangeError error)
    {}

    /**
     * @brief A sequential arrange was not applied because the object named @p object_name is out
     * of the range of coordinates of the solver (SequentialArrangeError::ObjectOutOfRange). By
     * default, reported as on_sequential_arrange_failed() with that error.
     */
    virtual void on_sequential_arrange_object_out_of_range(
        Domain::SelectionId project_id,
        const std::string& object_name
    )
    {
        on_sequential_arrange_failed(project_id, SequentialArrangeError::ObjectOutOfRange);
    }

    /**
     * @brief A sequential arrange was applied, but some arranged objects also have instances on
     * the beds of other printers, which were not moved.
     */
    virtual void on_sequential_arrange_kept_other_printers(Domain::SelectionId project_id) {}
};
} // namespace Slic3r::Biz
