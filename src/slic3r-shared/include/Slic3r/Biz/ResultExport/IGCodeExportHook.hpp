#pragma once

#include "Slic3r/Biz/libpgcode/LineView.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::Biz::ResultExport {

// The prefix of the names of the jobs which run the `on_export` entry points of an export.
inline constexpr std::string_view GCODE_EXPORT_HOOK_JOB_PREFIX{"post_process_export_"};

/**
 * @brief What one export or upload of the G-code of a plate passes to the `on_export` entry points
 * of its post-processors (spec E06, 7.6).
 */
struct GCodeExportHookInput
{
    // The plan and the input of the chain that produced the G-code.
    std::shared_ptr<const GCode::PostProcessExportContext> context;
    // The final G-code (prologue, body, epilogue).
    std::shared_ptr<const libpgcode::LineView> gcode;
    // "file", "removable_media" or the type of the print host ("prusalink", "prusaconnect",
    // "octoprint", ...).
    std::string target;
    // The file name of the output, without a directory.
    std::string output_name;
    // The extension of the output format, e.g. ".gcode" or ".bgcode".
    std::string output_extension;
    // Whether the output is binary G-code.
    bool binary{false};
    // The time of the export, ISO 8601 local time.
    std::string timestamp;
};

/**
 * @brief What the `on_export` entry points decided.
 */
struct GCodeExportHookResult
{
    // The file name of the output, changed if a post-processor renamed it.
    std::string output_name;
    // Warnings of the post-processors, each with the id of its post-processor.
    std::vector<std::string> warnings;
    // Why the export is aborted (an error or `ctx.fail()` of a post-processor); nothing is
    // written or uploaded then.
    std::optional<std::string> error;
    // True if the export was cancelled.
    bool canceled{false};
};

/**
 * @brief Runs the `on_export` entry points of the post-processors of a plate before its G-code is
 * exported or uploaded. Injected into ProjectInteractor by the application.
 */
class IGCodeExportHook
{
public:
    virtual ~IGCodeExportHook() = default;

    /**
     * @brief Runs the entry points in the order of the plan. Called on a worker thread, several
     * exports may call it at the same time.
     *
     * @param is_canceled True once the export is cancelled; the hook then stops as soon as
     * possible.
     */
    virtual GCodeExportHookResult run_on_export(
        const GCodeExportHookInput& input,
        const std::function<bool()>& is_canceled
    ) const = 0;
};

} // namespace Slic3r::Biz::ResultExport
