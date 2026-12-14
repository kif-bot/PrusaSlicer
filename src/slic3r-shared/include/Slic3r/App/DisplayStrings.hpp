#pragma once

#include <string>
#include "Slic3r/Biz/IArrangeEventsListener.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "libslic3r/SlicingStatus.hpp"

namespace Slic3r::App {
std::string to_display_string(Biz::Slicing::ErrorCode code);
std::string to_display_string(Biz::Slicing::Error error, const Domain::Project& project);
std::string to_display_string(Biz::Slicing::Warning warning, const Domain::Project& project);
std::string to_display_string(Biz::Slicing::ProgressInfo info);
std::string to_display_string(Biz::SequentialArrangeError error);

/**
 * @brief Biz::SequentialArrangeError::ObjectOutOfRange for the object named @p object_name.
 */
std::string sequential_arrange_out_of_range_text(const std::string& object_name);

/**
 * @brief Note of a sequential arrange that did not move the instances on other printers' beds.
 */
std::string sequential_arrange_kept_other_printers_text();
} // namespace Slic3r::App
