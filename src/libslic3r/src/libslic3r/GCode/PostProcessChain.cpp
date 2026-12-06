#include "libslic3r/GCode/PostProcessChain.hpp"

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"
#include "Slic3r/Biz/libpgcode/Processor.hpp"
#include "Slic3r/Biz/libpgcode/Sections.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Log.hpp"
#include "libslic3r/CanceledException.hpp"
#include "libslic3r/GCode/PostProcessor.hpp"

#include <algorithm>
#include <exception>
#include <string_view>
#include <utility>

namespace Slic3r::GCode {

namespace {

using Biz::libpgcode::LineView;
using Biz::libpgcode::ProcessorResult;

Biz::Slicing::Exception post_processor_error(
    std::string message,
    std::string plugin_id                              = {},
    std::optional<Domain::PostProcessorEntryRef> entry = std::nullopt,
    std::string location                               = {}
)
{
    std::vector<std::string> item_keys;
    if (entry) {
        item_keys.emplace_back(Domain::config_key(entry->list));
    }
    return Biz::Slicing::Exception{Biz::Slicing::Error{
        .code      = Biz::Slicing::ErrorCode::PostProcessor,
        .item_keys = std::move(item_keys),
        .payload   = Biz::Slicing::PostProcessorErrorPayload{
              .plugin_id = std::move(plugin_id),
              .entry     = entry,
              .message   = std::move(message),
              .location  = std::move(location),
        },
    }};
}

Biz::Slicing::Warning post_processor_warning(
    std::string message,
    std::string plugin_id,
    std::optional<Domain::PostProcessorEntryRef> entry
)
{
    std::vector<std::string> item_keys;
    if (entry) {
        item_keys.emplace_back(Domain::config_key(entry->list));
    }
    return Biz::Slicing::Warning{
        .code      = Biz::Slicing::WarningCode::PostProcessor,
        .item_keys = std::move(item_keys),
        .payload   = Biz::Slicing::PostProcessorWarningPayload{
              .plugin_id = std::move(plugin_id),
              .entry     = entry,
              .message   = std::move(message),
        },
    };
}

// One line per element, an element with line breaks becomes several lines.
LineView header_lines(const std::vector<std::string>& texts)
{
    std::string out;
    for (const std::string& text : texts) {
        std::string_view rest{text};
        while (true) {
            const size_t end{rest.find('\n')};
            std::string_view line{rest.substr(0, end)};
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            out.append(line);
            out += '\n';
            if (end == std::string_view::npos) {
                break;
            }
            rest.remove_prefix(end + 1);
        }
    }
    return out.empty() ? LineView{} : LineView{std::move(out)};
}

size_t count_layer_changes(const LineView& gcode)
{
    const std::string_view tag{Biz::libpgcode::reserved_tag(Biz::libpgcode::Tags::Layer_Change)};
    size_t count{0};
    for (std::string_view line : gcode) {
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
            line.remove_suffix(1);
        }
        if (line.size() == tag.size() + 1 && line.front() == ';' && line.substr(1) == tag) {
            ++count;
        }
    }
    return count;
}

// Sum of the times (normal mode) of the moves of each layer.
std::vector<float> layer_times(const ProcessorResult& result)
{
    std::vector<float> times;
    for (const Biz::libpgcode::MoveVertex& move : *result.const_moves()) {
        if (times.size() <= move.layer_id) {
            times.resize(size_t(move.layer_id) + 1, 0.f);
        }
        times[move.layer_id] += move.time[size_t(Biz::libpgcode::TimeMode::Normal)];
    }
    return times;
}

const Domain::PostProcessPlanEntry*
find_entry(const Domain::PostProcessPlan& plan, const std::string& plugin_id)
{
    const auto it{std::find_if(
        plan.entries.begin(),
        plan.entries.end(),
        [&](const auto& entry) { return entry.plugin_id == plugin_id; }
    )};
    return it == plan.entries.end() ? nullptr : &*it;
}

// Runs the hook, every failure of it becomes an error of the post-processing.
PostProcessOutput run_hook(const PostProcessChainSetup& setup, const PostProcessInput& input)
{
    const auto progress = [&setup](const float fraction, const std::string& /* title */)
    { setup.progress(fraction, Biz::Slicing::ProgressInfo::PostProcessingGCode); };
    try {
        return setup.hook.run(setup.plan, input, setup.is_canceled, progress);
    } catch (const Biz::Slicing::Exception&) {
        throw;
    } catch (const Biz::Slicing::CanceledException&) {
        throw;
    } catch (const std::exception& error) {
        throw post_processor_error(error.what());
    } catch (...) {
        throw post_processor_error("Unknown error.");
    }
}

} // namespace

void check_post_process_plan(const Domain::PostProcessPlan& plan, const IPostProcessHook* hook)
{
    if (!plan.errors.empty()) {
        const Domain::PostProcessPlanIssue& error{plan.errors.front()};
        throw post_processor_error(error.message, error.plugin_id, error.source);
    }
    if (!plan.entries.empty() && hook == nullptr) {
        throw post_processor_error("G-code post-processing is not available.");
    }
}

std::vector<Biz::Slicing::Warning> post_process_plan_warnings(const Domain::PostProcessPlan& plan)
{
    std::vector<Biz::Slicing::Warning> warnings;
    for (const Domain::PostProcessPlanIssue& warning : plan.warnings) {
        warnings.push_back(
            post_processor_warning(warning.message, warning.plugin_id, warning.source)
        );
    }
    return warnings;
}

Biz::Slicing::FDMResultPayload
run_post_process_chain(ProcessorResult&& generated, const PostProcessChainSetup& setup)
{
    using namespace Biz::libpgcode;
    ASSERT(!setup.plan.entries.empty());

    // The sections of the generated G-code, before the built-in post-process adds the M73 lines.
    Sections sections{split_sections(generated.gcode())};
    const size_t layer_changes_before{count_layer_changes(sections.body)};

    // The "before" result, its warnings come again with the final result.
    ProcessorResult before{GCode::post_process(
        setup.post_processor_config,
        std::move(generated),
        setup.extruders,
        setup.extra_print_statistics,
        [](Biz::Slicing::Warning) {}
    )};
    setup.throw_if_canceled();

    PostProcessOutput output;
    {
        const PostProcessInput input{
            .body         = sections.body,
            .config       = setup.config,
            .stats        = before.print_statistics,
            .layer_times  = layer_times(before),
            .thumbnails   = setup.thumbnails,
            .slicing_id   = setup.slicing_id,
            .plate_name   = setup.plate_name,
            .slicing_time = setup.slicing_time,
        };
        setup.progress(0.f, Biz::Slicing::ProgressInfo::PostProcessingGCode);
        output = run_hook(setup, input);
    }
    setup.throw_if_canceled();
    sections.body = LineView{};

    for (Biz::Slicing::Warning& warning : output.warnings) {
        setup.warning_callback(std::move(warning));
    }

    const Domain::PostProcessPlanEntry& last_entry{setup.plan.entries.back()};
    if (output.body.empty()) {
        throw post_processor_error(
            "Post-processor " + last_entry.plugin_id + " produced empty G-code.",
            last_entry.plugin_id,
            last_entry.source
        );
    }

    if (const size_t layer_changes{count_layer_changes(output.body)};
        layer_changes != layer_changes_before)
    {
        // The first post-processor which changed the number of layer changes, if known.
        std::string plugin_id{last_entry.plugin_id};
        for (const PostProcessorRunInfo& run : output.run_info) {
            if (run.layer_changes && *run.layer_changes != layer_changes_before) {
                plugin_id = run.plugin_id;
                break;
            }
        }
        const Domain::PostProcessPlanEntry* entry{find_entry(setup.plan, plugin_id)};
        setup.warning_callback(post_processor_warning(
            "The number of layers changed from "
                + std::to_string(layer_changes_before)
                + " to "
                + std::to_string(layer_changes)
                + ".",
            plugin_id,
            entry ? std::optional{entry->source} : std::nullopt
        ));
    }

    const LineView assembled{assemble_sections(
        sections.prologue,
        header_lines(output.header_prepend),
        header_lines(output.header_append),
        output.body,
        sections.epilogue
    )};
    output.body = LineView{};

    // Analyse the post-processed G-code from scratch.
    setup.progress(0.f, Biz::Slicing::ProgressInfo::AnalysingPostProcessedGCode);
    Processor processor{ProcessorConfig{setup.processor_config}};
    processor.process_buffer(
        std::string{assembled.str()},
        [&setup](const float fraction)
        { setup.progress(fraction, Biz::Slicing::ProgressInfo::AnalysingPostProcessedGCode); }
    );
    ProcessorResult after{processor.finalize()};
    const std::vector<MoveKind> kinds{std::move(after.line_kinds)};
    after.line_kinds = {};
    // A hook may drop the contexts of the body, then the final G-code has none.
    if (!attach_contexts(after.gcode(), assembled, kinds) && assembled.has_contexts()) {
        SPDLOG_ERROR("The line contexts do not match the post-processed G-code, they are dropped.");
    }
    setup.throw_if_canceled();

    if (std::none_of(
            after.const_moves()->begin(),
            after.const_moves()->end(),
            [](const MoveVertex& move) { return move.is_extrusion(); }
        ))
    {
        throw post_processor_error(
            "The post-processed G-code contains no extrusion.",
            last_entry.plugin_id,
            last_entry.source
        );
    }

    after = GCode::post_process(
        processor.post_processor_config(),
        std::move(after),
        setup.extruders,
        setup.extra_print_statistics,
        setup.warning_callback
    );

    return Biz::Slicing::FDMResultPayload{
        .result          = std::move(after),
        .before          = std::move(before),
        .post_processors = std::move(output.run_info),
    };
}

} // namespace Slic3r::GCode
