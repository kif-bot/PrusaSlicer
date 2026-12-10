#pragma once

#include "Slic3r/Domain/Point.hpp"
#include "Slic3r/Domain/SelectionId.hpp"

#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace Slic3r::Biz {
struct CheckedSequentialArrange;
} // namespace Slic3r::Biz

namespace Slic3r::App {
class InitParams;
struct TransformParams;
} // namespace Slic3r::App

namespace Slic3r::App::CLI {
class CLIRuntime;

/**
 * @brief Moves all instances of the selected project so that the center of the common bounding
 * box of the printable ones lies at @p center_point (XY only, Z is kept).
 */
void center_selected_project_around_point(CLIRuntime& runtime, const Domain::Vec2d& center_point);

/**
 * @brief Moves the instances of every bed of the selected project so that the center of the
 * common bounding box of the printable ones lies at @p center_point in the coordinates of their bed
 * (XY only, Z is kept).
 *
 * Instances partially outside of a bed move with it, printable instances on no bed move with the
 * first bed. Instances that are not printable are not sliced: they do not decide the placement,
 * and they stay where they are when they are on no bed. The beds keep their instances, so with a
 * single bed this centers the whole project.
 */
void
center_selected_project_beds_around_point(CLIRuntime& runtime, const Domain::Vec2d& center_point);

/**
 * @brief Whether arrange_and_wait() prints a failed arrange for sequential printing. The caller
 * decides what the failure means for the run.
 */
enum class SequentialArrangeFailure
{
    // Print the error.
    Error,
    // Print nothing: the final arrange decides.
    Silent
};

/**
 * @brief Arranges all instances of the given project on its beds through the
 * ArrangeInteractor and waits for the asynchronous arrangement to finish.
 *
 * Every printer arranges the instances on its beds, the selected printer also the instances on no
 * bed. Instances that do not fit on the existing beds are arranged onto new beds. With
 * complete_objects, the arrange is sequential: when it fails, it is reported as @p on_failure says
 * and the remaining printers are not arranged.
 * @param allow_rotations Let the arrange rotate the instances (--arrange-rotations).
 * @param allow_sequential Arrange for sequential printing with complete_objects, every printer on
 * its beds. Otherwise only the selected printer gets the ordinary arrange, as before.
 * @return Whether no sequential arrange failed.
 */
bool arrange_and_wait(
    CLIRuntime& runtime,
    Domain::SelectionId project_id,
    bool allow_rotations,
    SequentialArrangeFailure on_failure = SequentialArrangeFailure::Error,
    bool allow_sequential               = true
);

/**
 * @brief The results of check_sequential_arrange_and_wait(), one for each printer with
 * complete_objects.
 */
using CheckedSequentialArranges = std::vector<Biz::CheckedSequentialArrange>;

/**
 * @brief Hooks into the sequential arrange of the command line application, for the tests. The
 * application sets none, and a hook that is not set does nothing.
 */
struct SequentialArrangeTestHooks
{
    /** Called each time a printer starts the sequential arrange solver, to check or to arrange. */
    std::function<void()> on_solve;
    /**
     * Called with the result of the check of each printer, as the interactor gives it, before
     * check_sequential_arrange_and_wait() uses it. It may change it, e.g. drop it as a canceled
     * check does.
     */
    std::function<void(std::optional<Biz::CheckedSequentialArrange>& result)> on_check_result;
    /**
     * Called with the results of check_sequential_arrange_and_wait() before it returns them. It may
     * change them, e.g. to break what the slicing expects from them.
     */
    std::function<void(CheckedSequentialArranges& checked)> on_checked;
    /**
     * Called with the checked results of all projects once the final arrange before the writers
     * passed. It may change them, e.g. drop the results of a project.
     */
    std::function<void(std::map<Domain::SelectionId, CheckedSequentialArranges>& checked_projects)>
        on_gate_passed;
};

/**
 * @brief Replaces the test hooks used by the next runs. Empty hooks restore the default.
 */
void set_sequential_arrange_test_hooks(SequentialArrangeTestHooks hooks);

/**
 * @brief The test hooks set by set_sequential_arrange_test_hooks().
 */
const SequentialArrangeTestHooks& sequential_arrange_test_hooks();

/**
 * @brief Runs the sequential arrange of arrange_and_wait() for the printers with complete_objects,
 * without changing anything, and waits for it. A failure is printed as an error. A check that ends
 * without a result and without a reported failure, e.g. a canceled one, fails too.
 * @return The checked results, to be applied by apply_checked_arrange_and_wait(), or std::nullopt
 * when arrange_and_wait() would fail or a check gave no result.
 */
std::optional<CheckedSequentialArranges> check_sequential_arrange_and_wait(
    CLIRuntime& runtime,
    Domain::SelectionId project_id,
    bool allow_rotations
);

/**
 * @brief arrange_and_wait() with the results of check_sequential_arrange_and_wait(): the printers
 * with complete_objects apply their checked result without solving again, the other printers get
 * the ordinary arrange. Call it on the scene that was checked.
 * @return Whether every printer with complete_objects had a checked result and applied it. A
 * result with nothing to place applies as no change.
 */
bool apply_checked_arrange_and_wait(
    CLIRuntime& runtime,
    Domain::SelectionId project_id,
    bool allow_rotations,
    CheckedSequentialArranges checked
);

/**
 * @brief Whether the transforms place the model explicitly (--center, --align-xy,
 * --duplicate-grid). The model exports then keep that placement: the sequential arrange only
 * checks before them, and the slicing applies the checked result after them.
 */
bool has_explicit_placement(const TransformParams& transform);

/**
 * @brief Whether a printer of the project arranges for sequential printing (complete_objects).
 */
bool arranges_sequentially(CLIRuntime& runtime, Domain::SelectionId project_id);

bool process_transform(
    CLIRuntime& runtime,
    const InitParams& init_params,
    std::vector<Domain::SelectionId>& project_ids
);

} // namespace Slic3r::App::CLI
