#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <lua.hpp>
#include <sol/sol.hpp>


namespace Slic3r::Biz::Lua {
class LuaEngine;
class Sandbox;

using LuaRegistry = std::function<void(LuaEngine&)>;

/**
 * @brief Why a run of a pipeline engine was stopped by the host.
 */
enum class AbortReason
{
    None,
    Cancelled,
    Timeout,
};

/**
 * @brief Sandboxed Lua state used by the plugins.
 *
 * Every engine opens the `base`, `table`, `math` and `string` libraries without `dofile`,
 * `loadfile` and `load`, and restricts `getmetatable` / `setmetatable` to tables.
 *
 * An engine constructed with PipelineOptions (the profile of the plugins that run inside the
 * slicing pipeline) additionally:
 * - limits the Lua heap (an allocation over the limit fails with a Lua memory error),
 * - stops the run when it is cancelled or exceeds its deadline (see abort_reason()),
 * - seeds `math.random` from PipelineOptions::random_seed and rejects `math.randomseed()`
 *   without arguments,
 * - rejects pattern subjects over 16 MiB in `string.find`, `match`, `gmatch` and `gsub`, and
 *   results of `string.rep` and `string.gsub` over PipelineOptions::output_limit,
 * - removes `string.dump`, keeps only the `"count"` option of `collectgarbage`, rejects
 *   metatables with a `__gc` field and redirects `print` to PipelineOptions::log,
 * - provides the `json` and `base64` modules.
 * .
 * The limits are enforced at Lua instruction granularity and at the entry of every function the
 * engine provides. A single call of a standard library C function (for example a pattern match
 * with heavy backtracking) is not interrupted, so these limits are best-effort.
 */
class LuaEngine
{
public:
    using FilePathResolveFn = std::function<std::string(const std::string&)>;

    /**
     * @brief Profile of the plugins that run inside the slicing pipeline.
     *
     * A limit of 0 means unlimited.
     */
    struct PipelineOptions
    {
        /// Maximum size of the Lua heap in bytes.
        std::size_t memory_limit{0};
        /// Maximum size in bytes of a single string produced by the guarded string functions and
        /// by the `json` and `base64` encoders.
        std::size_t output_limit{0};
        /// The run is stopped when this time point is reached.
        std::optional<std::chrono::steady_clock::time_point> deadline;
        /// Polled on the Lua thread; the run is stopped when it returns true.
        std::function<bool()> cancel_requested;
        /// Seed of `math.random`.
        std::uint64_t random_seed{0};
        /// Receives the text of every `print` call (without a trailing newline).
        std::function<void(std::string_view)> log;
    };

    /// Engine of the `project.plugin` and `print.print_mode` plugin types.
    LuaEngine();
    /// Engine with the pipeline profile.
    explicit LuaEngine(PipelineOptions options);
    ~LuaEngine();

    LuaEngine(const LuaEngine&)            = delete;
    LuaEngine& operator=(const LuaEngine&) = delete;
    LuaEngine(LuaEngine&&)                 = delete;
    LuaEngine& operator=(LuaEngine&&)      = delete;

    void open_registry(const LuaRegistry& registry);
    sol::protected_function_result run_script(const std::string& source);
    sol::protected_function_result run_file(const std::string& file_path);

    sol::state& state() { return m_state; }
    const sol::state& state() const { return m_state; }

    void set_path_resolver(FilePathResolveFn&& resolver);
    const FilePathResolveFn& path_resolver() const;
    std::string resolve_file(const std::string& path) const;

    /**
     * @brief Reason why the run was stopped, AbortReason::None if it was not.
     *
     * The abort is sticky: once set, every following Lua instruction and every call of a host
     * function raises a Lua error again, so `pcall` and `xpcall` cannot swallow it. The host
     * must check this after the run regardless of the result of the Lua call.
     * Always AbortReason::None for an engine without the pipeline profile.
     */
    AbortReason abort_reason() const;

    /**
     * @brief Check for cancellation and deadline from a host function bound through sol.
     *
     * Throws LuaException when the run is (or becomes) aborted; sol turns it into a Lua error.
     * Host functions that loop over large inputs call it periodically. Does nothing for an
     * engine without the pipeline profile.
     */
    void throw_if_aborted();

private:
    std::unique_ptr<Sandbox> m_sandbox;
    sol::state m_state;
    FilePathResolveFn m_path_resolver{nullptr};
};

} // namespace Slic3r::Biz::Lua
