#pragma once

#include "libslic3r/FDMResultPayload.hpp"

#include <cstdint>

namespace Slic3r::Biz::Slicing {

/**
 * @brief Which G-code of a post-processed plate the preview shows (spec E06, 9): the G-code the
 * slicer generated or the G-code after the post-processors, which is exported.
 */
enum class PostProcessView : uint8_t
{
    Before,
    After
};

/**
 * @brief Whether the preview offers the choice: only when post-processors ran on the plate.
 */
bool has_post_process_view(const FDMResultPayload& payload);

/**
 * @brief The result the preview shows for the view: the result before the post-processors only
 * when they ran and Before is selected, else the final result.
 */
const libpgcode::ProcessorResult&
preview_result(const FDMResultPayload& payload, PostProcessView view);

} // namespace Slic3r::Biz::Slicing
