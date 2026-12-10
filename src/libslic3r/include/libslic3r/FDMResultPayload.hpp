#pragma once

#include "Slic3r/Biz/libpgcode/ProcessorResult.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <memory>
#include <optional>
#include <vector>

namespace Slic3r::Biz::Slicing {

/**
 * @brief The G-code result of a plate.
 *
 * Holds the G-code of the plate before post-processing too, if post-processors ran. Export, file
 * names, statistics and checks use the final result.
 */
struct FDMResultPayload
{
    // The final result, after the G-code post-processors if any ran.
    libpgcode::ProcessorResult result;
    // The result before the G-code post-processors, only if some ran.
    std::optional<libpgcode::ProcessorResult> before;
    std::vector<GCode::PostProcessorRunInfo> post_processors;
    // What the `on_export` entry points of the post-processors read, only if some ran.
    std::shared_ptr<const GCode::PostProcessExportContext> export_context;
};

} // namespace Slic3r::Biz::Slicing
