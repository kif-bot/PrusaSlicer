#include "Slic3r/App/Lua/GCodePostProcessorRunner.hpp"

#include "GCodePostProcessorApi.hpp"
#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/libpgcode/Utils.hpp"
#include "Slic3r/Log.hpp"
#include "libslic3r/CanceledException.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <memory>
#include <regex>
#include <utility>

namespace Slic3r::App::Lua {

namespace {

using Biz::Lua::AbortReason;
using Biz::Lua::LuaEngine;

/**
 * @brief The message and the location ("file.lua:12") of a Lua error with a traceback.
 *
 * The location is the position in the message if it has one, else the innermost Lua frame of the
 * traceback (an error raised by the host API has no position).
 */
std::pair<std::string, std::string> split_lua_error(const std::string& error)
{
    // A file name may contain spaces ("pause at height.lua"), the shortest match wins.
    static const std::regex positioned{R"(^([^:\n]+?\.lua):(\d+): ([\s\S]*)$)"};
    static const std::regex frame{R"(^\s*([^:\n]+?\.lua):(\d+):)"};

    const size_t traceback_start{error.find("\nstack traceback:")};
    std::string message{error.substr(0, traceback_start)};
    std::string location;
    if (std::smatch match; std::regex_match(message, match, positioned)) {
        location = match[1].str() + ":" + match[2].str();
        message  = match[3].str();
    } else if (traceback_start != std::string::npos) {
        size_t begin{error.find('\n', traceback_start + 1)};
        while (begin != std::string::npos) {
            ++begin;
            const size_t end{error.find('\n', begin)};
            const std::string line{
                error.substr(begin, end == std::string::npos ? end : end - begin)
            };
            if (std::smatch match; std::regex_search(line, match, frame)) {
                location = match[1].str() + ":" + match[2].str();
                break;
            }
            begin = end;
        }
    }
    return {std::move(message), std::move(location)};
}

std::string limit_message(const std::string& what)
{
    return fmt::format(
        "{} The limit can be raised in the preferences or by an option of the command line (0 "
        "means unlimited).",
        what
    );
}

} // namespace

// ---- Limits -----------------------------------------------------------------------------------

std::chrono::seconds GCodePostProcessorLimits::process_timeout_or_default() const
{
    return process_timeout.value_or(DEFAULT_PROCESS_TIMEOUT);
}

std::chrono::seconds GCodePostProcessorLimits::export_timeout_or_default() const
{
    return export_timeout.value_or(DEFAULT_EXPORT_TIMEOUT);
}

std::size_t GCodePostProcessorLimits::memory_limit_for(const std::size_t input_size) const
{
    if (memory_limit) {
        return *memory_limit;
    }
    return std::max<std::size_t>(1024 * MIB, 4 * input_size);
}

std::size_t GCodePostProcessorLimits::output_limit_for(const std::size_t input_size) const
{
    if (output_limit) {
        return *output_limit;
    }
    return 8 * input_size + 64 * MIB;
}

GCodePostProcessorLimits limits_from_preferences(
    const int process_timeout_s,
    const int memory_limit_mib,
    const int output_limit_mib,
    const int export_timeout_s
)
{
    GCodePostProcessorLimits limits;
    if (process_timeout_s >= 0) {
        limits.process_timeout = std::chrono::seconds{process_timeout_s};
    }
    if (export_timeout_s >= 0) {
        limits.export_timeout = std::chrono::seconds{export_timeout_s};
    }
    if (memory_limit_mib >= 0) {
        limits.memory_limit = std::size_t(memory_limit_mib) * GCodePostProcessorLimits::MIB;
    }
    if (output_limit_mib >= 0) {
        limits.output_limit = std::size_t(output_limit_mib) * GCodePostProcessorLimits::MIB;
    }
    return limits;
}

// ---- Runner -----------------------------------------------------------------------------------

GCodePostProcessorRunner::GCodePostProcessorRunner(
    GCodePostProcessorLimits limits,
    boost::filesystem::path store_directory
) :
    m_limits(std::move(limits)),
    m_store_directory(std::move(store_directory))
{}

void GCodePostProcessorRunner::set_limits(GCodePostProcessorLimits limits)
{
    const std::lock_guard lock{m_mutex};
    m_limits = std::move(limits);
}

GCodePostProcessorLimits GCodePostProcessorRunner::limits() const
{
    const std::lock_guard lock{m_mutex};
    return m_limits;
}

GCode::PostProcessOutput GCodePostProcessorRunner::run(
    const Domain::PostProcessPlan& plan,
    const GCode::PostProcessInput& input,
    const std::function<bool()>& is_canceled,
    const std::function<void(float, const std::string&)>& progress
) const
{
    const GCodePostProcessorLimits limits{this->limits()};
    GCode::PostProcessOutput output;
    // The input of the current post-processor: the body, then the output of the previous one.
    Biz::libpgcode::LineView current;
    const Biz::libpgcode::LineView* body{&input.body};
    const size_t count{plan.entries.size()};

    for (size_t i = 0; i < count; ++i) {
        const Domain::PostProcessPlanEntry& entry{plan.entries[i]};
        const auto fail = [&](std::string message, std::string location = {})
        {
            throw GCode::post_processor_error(
                std::move(message),
                entry.plugin_id,
                entry.source,
                std::move(location)
            );
        };
        if (is_canceled && is_canceled()) {
            throw Biz::Slicing::CanceledException{};
        }
        if (progress) {
            progress(float(i) / float(count), entry.title);
        }
        if (!entry.bundle_files) {
            fail("The files of the post-processor are not available.");
        }
        const auto script{entry.bundle_files->find(entry.script)};
        if (script == entry.bundle_files->end()) {
            fail(fmt::format("The plugin bundle has no file {}.", entry.script));
        }

        const auto start{std::chrono::steady_clock::now()};
        const size_t input_size{body->size_in_bytes()};
        const std::chrono::seconds timeout{limits.process_timeout_or_default()};
        const size_t memory_limit{limits.memory_limit_for(input_size)};
        const size_t output_limit{limits.output_limit_for(input_size)};
        LuaEngine::PipelineOptions options{
            .memory_limit     = memory_limit,
            .output_limit     = output_limit,
            .deadline         = timeout.count() > 0 ? std::optional{start + timeout} : std::nullopt,
            .cancel_requested = is_canceled,
            .random_seed      = post_processor_seed(entry.plugin_id, entry.params),
            .log              = [&entry](const std::string_view message)
            { SPDLOG_INFO("Post-processor {}: {}", entry.plugin_id, message); },
        };

        // The engine outlives the run, which holds Lua references.
        LuaEngine engine{std::move(options)};
        PostProcessorRun run{PostProcessorRunSetup{
            .plan         = plan,
            .entry_index  = i,
            .body         = *body,
            .input        = input,
            .output_limit = output_limit,
            .progress     = [&progress, &entry, i, count](const float fraction)
            {
                if (progress) {
                    progress(
                        (float(i) + std::clamp(fraction, 0.f, 1.f)) / float(count),
                        entry.title
                    );
                }
            },
        }};

        // Polls the cancellation and the deadline (native work after the last Lua call may cross
        // them) and fails the run if it is aborted.
        const auto check_abort = [&]
        {
            switch (engine.poll()) {
            case AbortReason::Cancelled:
                throw Biz::Slicing::CanceledException{};
            case AbortReason::Timeout:
                fail(limit_message(
                    fmt::format(
                        "The post-processor ran longer than the limit of {} s.",
                        timeout.count()
                    )
                ));
                break;
            case AbortReason::MemoryLimit:
                fail(limit_message(
                    fmt::format(
                        "The post-processor used more memory than the limit of {} MiB.",
                        (memory_limit + GCodePostProcessorLimits::MIB - 1)
                            / GCodePostProcessorLimits::MIB
                    )
                ));
                break;
            case AbortReason::None:
                break;
            }
        };

        std::optional<std::string> error;
        try {
            run.register_api(engine);
            if (engine.poll() == AbortReason::None) {
                const LuaEngine::LoadResult loaded{engine.load(script->second, "@" + entry.script)};
                if (!loaded.error.empty()) {
                    error = loaded.error;
                } else {
                    error = engine.call(loaded.function, {});
                    if (!error && engine.poll() == AbortReason::None) {
                        error = run.call_process(engine);
                    }
                }
            }
        } catch (const std::exception& e) {
            error = e.what();
        }

        check_abort();
        if (const std::optional<PostProcessorRun::Failure>& failure{run.failure()}) {
            fail(failure->message, failure->location);
        }
        if (error) {
            auto [message, location] = split_lua_error(*error);
            fail(std::move(message), std::move(location));
        }

        Biz::libpgcode::LineView produced{run.take_output()};
        const size_t layer_changes{Biz::libpgcode::count_layer_changes(produced)};
        // A cancellation or the deadline during the final native work: the derivation of the
        // written lines, the index of the output and the count of its layer changes.
        check_abort();
        if (produced.empty()) {
            fail("The post-processor produced no G-code.");
        }
        std::ranges::move(run.header_prepend(), std::back_inserter(output.header_prepend));
        std::ranges::move(run.header_append(), std::back_inserter(output.header_append));
        const std::vector<std::string> warnings{run.warnings()};
        for (const std::string& warning : warnings) {
            output.warnings.push_back(
                GCode::post_processor_warning(warning, entry.plugin_id, entry.source)
            );
        }
        output.run_info.push_back(
            GCode::PostProcessorRunInfo{
                .plugin_id = entry.plugin_id,
                .title     = entry.title,
                .duration  = std::chrono::duration_cast<
                     std::chrono::milliseconds>(std::chrono::steady_clock::now() - start),
                .warnings      = warnings.size(),
                .layer_changes = layer_changes,
            }
        );
        current = std::move(produced);
        body    = &current;
    }
    if (progress) {
        progress(1.f, {});
    }
    output.body = body == &input.body ? input.body : std::move(current);
    return output;
}

Biz::ResultExport::GCodeExportHookResult GCodePostProcessorRunner::run_on_export(
    const Biz::ResultExport::GCodeExportHookInput& input,
    const std::function<bool()>& is_canceled
) const
{
    using Biz::ResultExport::GCodeExportHookResult;
    using Biz::ResultExport::PluginStoreTransaction;

    GCodeExportHookResult result{.output_name = input.output_name};
    if (!input.context || !input.gcode || input.context->plan.entries.empty()) {
        return result;
    }
    const GCode::PostProcessExportContext& context{*input.context};
    const Domain::PostProcessPlan& plan{context.plan};
    const GCodePostProcessorLimits limits{this->limits()};

    // Without a directory no bundle has a store: ctx.store raises.
    std::vector<std::string> bundle_ids;
    if (!m_store_directory.empty()) {
        for (const Domain::PostProcessPlanEntry& entry : plan.entries) {
            bundle_ids.push_back(entry.bundle_id);
        }
    }
    const std::unique_ptr<PluginStoreTransaction> store{
        PluginStoreTransaction::begin(m_store_directory, std::move(bundle_ids), is_canceled)
    };
    if (!store) {
        result.canceled = true;
        return result;
    }

    const Biz::libpgcode::LineView no_input;
    const GCode::PostProcessInput chain_input{
        .body               = context.input ? *context.input : no_input,
        .config             = context.config,
        .stats              = context.stats,
        .layer_times        = context.layer_times,
        .thumbnails         = context.thumbnails,
        .slicing_id         = context.slicing_id,
        .plate_name         = context.plate_name,
        .slicing_time       = context.slicing_time,
        .placeholder_parser = context.placeholder_parser.get(),
    };
    std::string output_name{input.output_name};
    const PostProcessorExportSetup export_setup{
        .target           = input.target,
        .output_extension = input.output_extension,
        .binary           = input.binary,
        .timestamp        = input.timestamp,
        .output_name      = output_name,
        .store            = *store,
    };
    const size_t input_size{input.gcode->size_in_bytes()};
    const std::chrono::seconds timeout{limits.export_timeout_or_default()};
    const size_t memory_limit{limits.memory_limit_for(input_size)};
    const size_t output_limit{limits.output_limit_for(input_size)};

    for (size_t i = 0; i < plan.entries.size(); ++i) {
        const Domain::PostProcessPlanEntry& entry{plan.entries[i]};
        const auto fail = [&](const std::string& message, const std::string& location = {})
        {
            result.error = fmt::format(
                "{}{}: {}",
                entry.plugin_id,
                location.empty() ? std::string{} : " " + location,
                message
            );
            return result;
        };
        if (is_canceled && is_canceled()) {
            result.canceled = true;
            return result;
        }
        if (!entry.bundle_files) {
            return fail("The files of the post-processor are not available.");
        }
        const auto script{entry.bundle_files->find(entry.script)};
        if (script == entry.bundle_files->end()) {
            return fail(fmt::format("The plugin bundle has no file {}.", entry.script));
        }

        const auto start{std::chrono::steady_clock::now()};
        LuaEngine::PipelineOptions options{
            .memory_limit     = memory_limit,
            .output_limit     = output_limit,
            .deadline         = timeout.count() > 0 ? std::optional{start + timeout} : std::nullopt,
            .cancel_requested = is_canceled,
            .random_seed      = post_processor_seed(entry.plugin_id, entry.params),
            .log              = [&entry](const std::string_view message)
            { SPDLOG_INFO("Post-processor {}: {}", entry.plugin_id, message); },
        };
        LuaEngine engine{std::move(options)};
        PostProcessorRun run{PostProcessorRunSetup{
            .plan         = plan,
            .entry_index  = i,
            .body         = *input.gcode,
            .input        = chain_input,
            .output_limit = output_limit,
            .export_setup = &export_setup,
        }};

        std::optional<std::string> error;
        try {
            run.register_api(engine);
            if (engine.poll() == AbortReason::None) {
                const LuaEngine::LoadResult loaded{engine.load(script->second, "@" + entry.script)};
                if (!loaded.error.empty()) {
                    error = loaded.error;
                } else {
                    error = engine.call(loaded.function, {});
                    if (!error && engine.poll() == AbortReason::None) {
                        error = run.call_on_export(engine);
                    }
                }
            }
        } catch (const std::exception& e) {
            error = e.what();
        }

        for (const std::string& warning : run.warnings()) {
            result.warnings.push_back(fmt::format("{}: {}", entry.plugin_id, warning));
        }
        switch (engine.poll()) {
        case AbortReason::Cancelled:
            result.canceled = true;
            return result;
        case AbortReason::Timeout:
            return fail(limit_message(
                fmt::format("on_export() ran longer than the limit of {} s.", timeout.count())
            ));
        case AbortReason::MemoryLimit:
            return fail(limit_message(
                fmt::format(
                    "on_export() used more memory than the limit of {} MiB.",
                    (memory_limit + GCodePostProcessorLimits::MIB - 1)
                        / GCodePostProcessorLimits::MIB
                )
            ));
        case AbortReason::None:
            break;
        }
        if (const std::optional<PostProcessorRun::Failure>& failure{run.failure()}) {
            return fail(failure->message, failure->location);
        }
        if (error) {
            const auto [message, location] = split_lua_error(*error);
            return fail(message, location);
        }
    }

    // A cancellation after the last entry: nothing is stored, as for one during an entry.
    if (is_canceled && is_canceled()) {
        result.canceled = true;
        return result;
    }
    // The export goes on if a store cannot be written.
    for (std::string& error : store->commit()) {
        SPDLOG_ERROR("{}", error);
        result.warnings.push_back(std::move(error));
    }
    result.output_name = std::move(output_name);
    return result;
}

} // namespace Slic3r::App::Lua
