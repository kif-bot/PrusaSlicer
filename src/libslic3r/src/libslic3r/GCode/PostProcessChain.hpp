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
#include <string_view>
#include <functional>
#include <string>
#include <vector>

namespace Slic3r::GCode {

/**
 * @brief The progress commands of the MakerWare and Sailfish flavors (M73 P) are written as these
 * placeholder comments while a post-processing plan is active, so the post-processors never see
 * the commands. The chain replaces them by M73 commands: in the "before" G-code as without a plan,
 * in the final G-code computed from the post-processed layer sequence.
 */
inline constexpr std::string_view LAYER_PROGRESS_PLACEHOLDER{"_GP_LAYER_PROGRESS_PLACEHOLDER"};
inline constexpr std::string_view END_PROGRESS_PLACEHOLDER{"_GP_END_PROGRESS_PLACEHOLDER"};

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
    // The placeholder parser of the custom G-code, for the post-processors, may be null.
    const Biz::Parser::PlaceholderParser* placeholder_parser{nullptr};
    // The progress command of the flavor for layer `num` of `count` (GCodeWriter::update_progress()),
    // empty for flavors without one; and the number of layers the generator counted.
    std::function<std::string(unsigned int num, unsigned int count, bool allow_100)>
        flavor_progress;
    unsigned int flavor_progress_layers{0};
    std::function<bool()> is_canceled;
    // Throws Biz::Slicing::CanceledException once the slicing is canceled.
    std::function<void()> throw_if_canceled;
    // Fraction [0, 1] of the phase and a detail (the title of the running post-processor).
    std::function<void(float, Biz::Slicing::ProgressInfo, const std::string&)> progress;
    std::function<void(Biz::Slicing::Warning)> warning_callback;
};

/**
 * @brief Runs the G-code post-processors on the generated G-code (spec E06, 4.2).
 *
 * The body of the generated G-code goes through the hook; the prologue and the epilogue are
 * re-attached around the new body, together with the header lines of the hook. The result is
 * analysed again and the built-in post-process (M73, statistics) runs on it.
 *
 * The output of the hook is checked first: a null character fails the chain, lines of the
 * post-processors which the binary G-code converter would read as metadata are turned into
 * comments (lines imitating the producer fail the chain), and the progress placeholders of the
 * flavor become M73 commands. The statistics the generator computed besides the G-code processor
 * (wipe tower totals, tool changes, printing extruders) follow the changes of the analysis.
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
