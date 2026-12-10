#pragma once

#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/SlicingId.hpp"

#include <tl/expected.hpp>

#include <string>

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Lua {

/**
 * @brief Disables the post-processor entry of a plate, as *Disable this entry* of the notification
 * of its error does (spec E06, 9).
 *
 * The settings of the plate are selected first if they are not, so that the change goes through
 * the normal preset flow (dirty, save, 3MF) and the user sees which settings changed.
 *
 * @param entry_value The config value of the entry when the error was reported: the entry is not
 * changed if the list changed since and the value at the position is another one, also another
 * entry of the same post-processor.
 * @return Why the entry was not disabled, e.g. the plate or the entry no longer exists.
 */
tl::expected<void, std::string> disable_post_processor_entry(
    Biz::ProjectInteractor& project_interactor,
    Domain::SlicingId slicing_id,
    Domain::PostProcessorEntryRef entry,
    const std::string& entry_value
);

} // namespace Slic3r::App::Lua
