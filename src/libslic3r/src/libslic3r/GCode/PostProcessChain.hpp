#pragma once

#include "Slic3r/Biz/libpgcode/PostProcessorConfig.hpp"
#include "Slic3r/Biz/libpgcode/ProcessorConfig.hpp"
#include "Slic3r/Biz/libpgcode/ProcessorResult.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"
#include "Slic3r/Domain/SlicingId.hpp"
#include "libslic3r/Extruder.hpp"
#include "libslic3r/FDMResultPayload.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"
#include "libslic3r/SlicingStatus.hpp"

#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace Slic3r::GCode {

/**
 * @brief Throws the error of a plan which cannot run: the first error of the plan, or a plan with
 * post-processors but no hook to run them.
 *
 * @throw Biz::Slicing::Exception with ErrorCode::PostProcessor.
 */
void check_post_process_plan(const Domain::PostProcessPlan& plan, const IPostProcessHook* hook);

/**
 * @brief The warnings of a plan as slicing warnings.
 */
std::vector<Biz::Slicing::Warning> post_process_plan_warnings(const Domain::PostProcessPlan& plan);

/**
 * @brief What the post-processing chain of the G-code export uses besides the generated G-code.
 */
struct PostProcessChainSetup
{
    const Domain::PostProcessPlan& plan;
    const IPostProcessHook& hook;
    // The configuration the generated G-code was analysed with. The post-processed G-code is
    // analysed again with it.
    const Biz::libpgcode::ProcessorConfig& processor_config;
    // The configuration of the built-in post-process of the generated G-code.
    const Biz::libpgcode::PostProcessorConfig& post_processor_config;
    const std::vector<Extruder>& extruders;
    const Domain::ExtraPrintStatistics& extra_print_statistics;
    const Domain::ConfigView& config;
    const std::vector<PostProcessThumbnail>& thumbnails;
    Domain::SlicingId slicing_id;
    std::string plate_name;
    std::time_t slicing_time{0};
    std::function<bool()> is_canceled;
    // Throws Biz::Slicing::CanceledException once the slicing is canceled.
    std::function<void()> throw_if_canceled;
    // Fraction [0, 1] of the step.
    std::function<void(float, Biz::Slicing::ProgressInfo)> progress;
    std::function<void(Biz::Slicing::Warning)> warning_callback;
};

/**
 * @brief Runs the G-code post-processors on the generated G-code (spec E06, 4.2).
 *
 * The body of the generated G-code goes through the hook; the prologue and the epilogue are
 * re-attached around the new body, together with the header lines of the hook. The result is
 * analysed again and the built-in post-process (M73, statistics) runs on it.
 *
 * @param generated The result of the G-code processor of the generated G-code, before the
 * built-in post-process.
 * @return The final result and, as "before", the generated G-code after the built-in
 * post-process.
 * @throw Biz::Slicing::Exception with ErrorCode::PostProcessor if the chain fails,
 * Biz::Slicing::CanceledException if the slicing is canceled.
 */
Biz::Slicing::FDMResultPayload run_post_process_chain(
    Biz::libpgcode::ProcessorResult&& generated,
    const PostProcessChainSetup& setup
);

} // namespace Slic3r::GCode
