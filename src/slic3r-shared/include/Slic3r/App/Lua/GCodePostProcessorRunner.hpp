#pragma once

#include "Slic3r/Biz/ResultExport/IGCodeExportHook.hpp"
#include "libslic3r/GCode/PostProcessHook.hpp"

#include <boost/filesystem/path.hpp>

#include <chrono>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string_view>

namespace Slic3r::App::Lua {

/**
 * @brief The limits of one run of a G-code post-processor (spec E06, 8.2).
 *
 * A limit without a value has its default; 0 means unlimited.
 */
struct GCodePostProcessorLimits
{
    // Wall time of `process`, 10 minutes by default.
    std::optional<std::chrono::seconds> process_timeout;
    // Wall time of `on_export`, 10 seconds by default.
    std::optional<std::chrono::seconds> export_timeout;
    // The Lua heap in bytes, max(1 GiB, 4 x the size of the input) by default.
    std::optional<std::size_t> memory_limit;
    // The output in bytes, 8 x the size of the input + 64 MiB by default.
    std::optional<std::size_t> output_limit;

    bool operator==(const GCodePostProcessorLimits&) const = default;

    static constexpr std::chrono::seconds DEFAULT_PROCESS_TIMEOUT{600};
    static constexpr std::chrono::seconds DEFAULT_EXPORT_TIMEOUT{10};
    static constexpr std::size_t MIB{1024 * 1024};

    std::chrono::seconds process_timeout_or_default() const;
    std::chrono::seconds export_timeout_or_default() const;
    std::size_t memory_limit_for(std::size_t input_size) const;
    std::size_t output_limit_for(std::size_t input_size) const;
};

/**
 * @brief Keys of the app preferences with the limits: the time in seconds, the sizes in MiB.
 * A negative value is the default, 0 means unlimited.
 */
inline constexpr std::string_view PROCESS_TIMEOUT_PREFERENCE{"post_process_timeout"};
inline constexpr std::string_view EXPORT_TIMEOUT_PREFERENCE{"post_process_export_timeout"};
inline constexpr std::string_view MEMORY_LIMIT_PREFERENCE{"post_process_memory_limit"};
inline constexpr std::string_view OUTPUT_LIMIT_PREFERENCE{"post_process_output_limit"};

/**
 * @brief The limits as the preferences store them (see PROCESS_TIMEOUT_PREFERENCE).
 */
GCodePostProcessorLimits limits_from_preferences(
    int process_timeout_s,
    int memory_limit_mib,
    int output_limit_mib,
    int export_timeout_s = -1
);

/**
 * @brief Runs the `gcode.post_processor` plugins of a plan on the body of a plate (spec E06, 7, 8).
 *
 * Each post-processor runs in a fresh Lua engine with the pipeline profile: its limits, a random
 * seed derived from the plugin id and its parameters, and the files of the bundle from the
 * snapshot of the plan (`require` reads them from memory too). The output of a post-processor is
 * the input of the next one. The first error stops the chain.
 *
 * Also runs the `on_export` entry points of the plan of an exported plate (spec E06, 7.6): each
 * in a fresh engine with the `on_export` limits, on the whole exported G-code, with the stores
 * of the bundles in `store_directory`.
 *
 * Thread-safe: plates may be post-processed and exported concurrently.
 */
class GCodePostProcessorRunner :
    public GCode::IPostProcessHook,
    public Biz::ResultExport::IGCodeExportHook
{
public:
    /**
     * @param store_directory The directory of the key/value stores of the bundles; without one,
     * `ctx.store` raises an error.
     */
    explicit GCodePostProcessorRunner(
        GCodePostProcessorLimits limits                 = {},
        boost::filesystem::path store_directory = {}
    );

    void set_limits(GCodePostProcessorLimits limits);
    GCodePostProcessorLimits limits() const;

    GCode::PostProcessOutput
    run(const Domain::PostProcessPlan& plan,
        const GCode::PostProcessInput& input,
        const std::function<bool()>& is_canceled,
        const std::function<void(float, const std::string&)>& progress) const override;

    Biz::ResultExport::GCodeExportHookResult run_on_export(
        const Biz::ResultExport::GCodeExportHookInput& input,
        const std::function<bool()>& is_canceled
    ) const override;

private:
    mutable std::mutex m_mutex;
    GCodePostProcessorLimits m_limits;
    const boost::filesystem::path m_store_directory;
};

} // namespace Slic3r::App::Lua
