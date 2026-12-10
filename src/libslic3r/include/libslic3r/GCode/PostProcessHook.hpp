#pragma once

#include "Slic3r/Biz/Parser/PlaceholderParser.hpp"
#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/Image.hpp"
#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "Slic3r/Domain/PrintStatistics.hpp"
#include "Slic3r/Domain/SlicingId.hpp"
#include "libslic3r/SlicingStatus.hpp"

#include <chrono>
#include <cstddef>
#include <ctime>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Slic3r::GCode {

/**
 * @brief A thumbnail image of the plate rendered for the G-code export.
 */
struct PostProcessThumbnail
{
    Domain::Image image;
    // True if the configured thumbnails write it to the G-code, false if only a post-processor
    // requested its size.
    bool in_gcode{false};
};

/**
 * @brief What a post-processing chain reads (spec E06, 4.4).
 *
 * The references are valid during IPostProcessHook::run() only.
 */
struct PostProcessInput
{
    // The body of the generated G-code (start G-code, layers, end G-code) with its line contexts
    // and object table (body.objects()). It contains no M73 lines, statistics or config blocks.
    const Biz::libpgcode::LineView& body;
    // The configuration of the plate.
    const Domain::ConfigView& config;
    // Statistics of the G-code before post-processing.
    const Domain::PrintStatistics& stats;
    // Estimated time of each layer (normal mode) before post-processing.
    std::vector<float> layer_times;
    // The configured thumbnails and those the post-processors requested.
    const std::vector<PostProcessThumbnail>& thumbnails;
    Domain::SlicingId slicing_id;
    std::string plate_name;
    // When the G-code export started, to freeze the time placeholders.
    std::time_t slicing_time{0};
    // The placeholder parser of the custom G-code of the plate (its config and the variables of
    // the G-code export), none if not available.
    const Biz::Parser::PlaceholderParser* placeholder_parser{nullptr};
};

/**
 * @brief What the `on_export` entry points of the post-processors of a plate read besides the
 * exported G-code (spec E06, 7.6): the plan and the input of the chain that produced the result.
 *
 * Kept with the result of a plate whose plan ran, shared and never changed.
 */
struct PostProcessExportContext
{
    Domain::PostProcessPlan plan;
    Domain::ConfigView config;
    // Statistics and layer times of the G-code before post-processing (`ctx.stats`).
    Domain::PrintStatistics stats;
    std::vector<float> layer_times;
    // The whole G-code before post-processing, with its line contexts (the layers of
    // `ctx.stats`).
    std::shared_ptr<const Biz::libpgcode::LineView> input;
    std::vector<PostProcessThumbnail> thumbnails;
    Domain::SlicingId slicing_id;
    std::string plate_name;
    std::time_t slicing_time{0};
    // A copy of the placeholder parser of the plate, none if the chain had none.
    std::shared_ptr<const Biz::Parser::PlaceholderParser> placeholder_parser;
};

/**
 * @brief How one post-processor of a chain ran.
 */
struct PostProcessorRunInfo
{
    std::string plugin_id;
    std::string title;
    std::chrono::milliseconds duration{0};
    std::size_t warnings{0};
    // Number of ;LAYER_CHANGE tags in the output of the post-processor, if counted.
    std::optional<std::size_t> layer_changes;
};

/**
 * @brief What a post-processing chain produced.
 */
struct PostProcessOutput
{
    // The new body, with line contexts if the hook keeps them.
    Biz::libpgcode::LineView body;
    // Lines added at the very top of the G-code and at the end of its prologue, one element per
    // line (an element with line breaks becomes several lines).
    std::vector<std::string> header_prepend;
    std::vector<std::string> header_append;
    std::vector<Biz::Slicing::Warning> warnings;
    std::vector<PostProcessorRunInfo> run_info;
};

/**
 * @brief The error of a failed post-processor (ErrorCode::PostProcessor), attributed to the config
 * list of its entry.
 */
Biz::Slicing::Exception post_processor_error(
    std::string message,
    std::string plugin_id                              = {},
    std::optional<Domain::PostProcessorEntryRef> entry = std::nullopt,
    std::string location                               = {},
    Domain::PostProcessorIssueKind kind                = Domain::PostProcessorIssueKind::Other,
    std::string entry_value                            = {}
);

/**
 * @brief A warning of a post-processor (WarningCode::PostProcessor), attributed to the config list
 * of its entry.
 */
Biz::Slicing::Warning post_processor_warning(
    std::string message,
    std::string plugin_id,
    std::optional<Domain::PostProcessorEntryRef> entry
);

/**
 * @brief Runs the G-code post-processors of a plate, injected into the slicing pipeline through
 * init_print(). The pipeline itself does not depend on how the post-processors are implemented.
 *
 * run() is called on the slicing thread of a plate, several plates may call it at the same time.
 */
class IPostProcessHook
{
public:
    virtual ~IPostProcessHook() = default;

    /**
     * @brief Runs the post-processors of the plan on the body, in the order of the plan.
     *
     * @param is_canceled True once the slicing is canceled, the hook then stops as soon as
     * possible (it may throw CanceledException).
     * @param progress Fraction [0, 1] of the chain done and the title of the running
     * post-processor.
     * @throw Biz::Slicing::Exception with ErrorCode::PostProcessor if a post-processor fails.
     */
    virtual PostProcessOutput
    run(const Domain::PostProcessPlan& plan,
        const PostProcessInput& input,
        const std::function<bool()>& is_canceled,
        const std::function<void(float, const std::string&)>& progress) const = 0;
};

} // namespace Slic3r::GCode
