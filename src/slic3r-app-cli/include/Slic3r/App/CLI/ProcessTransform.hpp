#pragma once

#include "Slic3r/Domain/Point.hpp"
#include "Slic3r/Domain/SelectionId.hpp"

#include <vector>

namespace Slic3r::App {
class InitParams;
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
 * @brief Arranges all instances of the given project on its beds through the
 * ArrangeInteractor and waits for the asynchronous arrangement to finish.
 *
 * Instances that do not fit on the existing beds are arranged onto new beds.
 * @param allow_rotations Let the arrange rotate the instances (--arrange-rotations).
 */
void arrange_and_wait(CLIRuntime& runtime, Domain::SelectionId project_id, bool allow_rotations);

bool process_transform(
    CLIRuntime& runtime,
    const InitParams& init_params,
    std::vector<Domain::SelectionId>& project_ids
);

} // namespace Slic3r::App::CLI
