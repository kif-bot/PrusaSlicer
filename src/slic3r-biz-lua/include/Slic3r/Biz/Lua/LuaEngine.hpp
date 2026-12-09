#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
    /// An allocation was refused by the memory limit even after Lua's emergency collection.
    MemoryLimit,
};

/**
 * @brief Sandboxed Lua state used by the plugins.
 *
 * Every engine opens the `base`, `table`, `math` and `string` libraries without `dofile`,
 * `loadfile` and `load`, and restricts `getmetatable` / `setmetatable` to tables.
 *
 * An engine constructed with PipelineOptions (the profile of the plugins that run inside the
 * slicing pipeline) additionally:
 * - limits the Lua heap: an allocation that the limit still refuses after Lua's emergency
 *   garbage collection stops the run like the deadline does (AbortReason::MemoryLimit), so
 *   `pcall` cannot catch it and the output never depends on the configured limit,
 * - stops the run when it is cancelled or exceeds its deadline (see abort_reason()),
 * - seeds `math.random` from PipelineOptions::random_seed and rejects `math.randomseed()`
 *   without arguments,
 * - rejects pattern subjects over 16 MiB in `string.find`, `match`, `gmatch` and `gsub`, and
 *   string results (including captures) of these functions and of `string.rep` over
 *   PipelineOptions::output_limit,
 * - removes `string.dump`, keeps only the `"count"` option of `collectgarbage`, rejects
 *   metatables with a `__gc` field and redirects `print` to PipelineOptions::log,
 * - converts tables, functions, userdata and threads without a `__tostring` metamethod to
 *   their `__name` or type name without an address in `tostring`, `print` and the `%s` of
 *   `string.format`, and rejects `%p` (addresses differ between runs; `pairs` order over
 *   table, function and userdata keys remains address-dependent),
 * - sorts with a fixed pivot sequence in `table.sort` (the order of equal elements is the same
 *   in every run),
 * - provides the `json` and `base64` modules.
 * .
 * The limits are enforced at Lua instruction granularity, at the entry of every function the
 * engine provides, periodically inside the loops of the functions it provides, and at the start
 * and end of run_script() and run_file(). A single call of a standard library C function (for
 * example a pattern match with heavy backtracking) is not interrupted, so these limits are
 * best-effort.
 *
 * Host code calls Lua through protected calls only (an unprotected Lua error, including a
 * memory error at the heap limit, would end in the panic handler; in the pipeline profile the
 * panic handler reports the error and lets Lua abort, it never throws through the C frames of
 * Lua). In the pipeline profile,
 * run_script() and run_file() use a message handler that is safe at the memory limit and with
 * hooks disabled; other protected calls through sol2 use the same handler by default, but a
 * plugin can replace that default (it is a global variable), so later host calls into plugin
 * functions pass message_handler() explicitly.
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
    /// Runs a chunk. Throws on a syntax or runtime error. In the pipeline profile, it also
    /// throws LuaException with the abort message when the run is cancelled, past its deadline
    /// or over its memory limit: before the chunk is compiled, before it runs, or when it ends.
    sol::protected_function_result run_script(const std::string& source);
    /// Like run_script(), with the name Lua reports the chunk under in error messages and
    /// tracebacks, e.g. "@main.lua" (see lua_load).
    sol::protected_function_result
    run_script(const std::string& source, const std::string& chunk_name);
    /// Like run_script(), for a file. In the pipeline profile, the first check comes before the
    /// file is opened, so a cancelled run is not reported as a missing file or a syntax error.
    sol::protected_function_result run_file(const std::string& file_path);

    /// Message handler of the pipeline profile (an invalid reference for the default engine).
    const sol::reference& message_handler() const
    {
        return m_message_handler;
    }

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

    /**
     * @brief Polls cancellation and deadline without raising (from host code), and returns the
     * abort reason. AbortReason::None for an engine without the pipeline profile.
     */
    AbortReason poll();

    /**
     * @brief Checks, before a host function allocates `bytes` (in the Lua heap or for data it
     * keeps while it runs), that they fit under the memory limit next to the Lua heap.
     *
     * If they do not, a full collection runs first, as before Lua refuses an allocation. If
     * they still do not, the run is aborted with AbortReason::MemoryLimit (sticky, like an
     * allocation the limit refuses) and LuaException is thrown. The objects the caller uses
     * must be referenced (the collection frees what is not). Does nothing without the
     * pipeline profile or without a memory limit.
     */
    void reserve_memory(std::uint64_t bytes);

    /**
     * @brief Throws LuaException if a result of `size` bytes that a host function produces (e.g.
     * an encoded image) exceeds PipelineOptions::output_limit; `what` names the function.
     * Does nothing without the pipeline profile or without an output limit.
     */
    void check_output_size(std::uint64_t size, std::string_view what) const;

    // ---- Host code with C++ objects in the pipeline profile ---------------------------------
    //
    // Lua is built as C, so a Lua error raised while C++ objects are alive skips their
    // destructors. In native mode (the functions below) the memory limit never refuses an
    // allocation; an allocation over it records the memory limit abort, which is raised once the
    // host code has returned to Lua. Native code must also index the tables of a plugin with raw
    // access only (no metamethods), and call plugin functions through call() only.

    /**
     * @brief The global table as a plain table reference, for raw access (sol2's global_table
     * does not support raw_get / raw_set).
     */
    sol::table globals();

    /**
     * @brief A host function that Lua code can call safely.
     *
     * Returns a C closure that calls `function` (typically a sol2 binding) in a protected call in
     * native mode. A pending abort is raised before and after the call, and the error of the
     * function is raised again from the closure, which has no C++ objects. Pipeline profile only.
     */
    sol::object guard(const sol::object& function);

    /**
     * @brief Runs host code that creates Lua values (e.g. the set-up of an API) inside a
     * protected call, in native mode. Rethrows the C++ exception of `body`; throws LuaException
     * if Lua raised.
     */
    void run_native(const std::function<void()>& body);

    /**
     * @brief Calls a Lua function in a protected call with the message handler; the limits are
     * enforced while it runs (also when called from native code). Returns the error message with
     * its traceback, or nothing; the first result is stored in `result` if given.
     */
    std::optional<std::string> call(
        const sol::object& function,
        const std::vector<sol::object>& args,
        sol::object* result = nullptr
    );

    /// A loaded chunk, or the error message of its syntax error.
    struct LoadResult
    {
        sol::object function;
        std::string error;
    };

    /**
     * @brief Compiles a text chunk (binary chunks are refused) with the memory limit enforced.
     * `chunk_name` is as in run_script(). Does not run it.
     */
    LoadResult load(const std::string& source, const std::string& chunk_name);

private:
    /// Loads a chunk of the pipeline profile; throws sol::error on a syntax error.
    sol::function load_pipeline_chunk(const std::string& source, const std::string& chunk_name);
    /// Runs a chunk of the pipeline profile, polling at its start and end.
    sol::protected_function_result run_pipeline_chunk(sol::function chunk);

    std::unique_ptr<Sandbox> m_sandbox;
    sol::state m_state;
    sol::reference m_message_handler;
    FilePathResolveFn m_path_resolver{nullptr};
};

} // namespace Slic3r::Biz::Lua
