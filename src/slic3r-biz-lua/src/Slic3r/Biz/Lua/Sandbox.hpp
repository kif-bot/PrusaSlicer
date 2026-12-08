#pragma once

#include "Slic3r/Biz/Lua/LuaEngine.hpp"

#include <cstddef>
#include <cstdint>

#include <lua.hpp>

namespace Slic3r::Biz::Lua {

/**
 * @brief State of the pipeline profile of one LuaEngine.
 *
 * It is the user data of the Lua allocator, so the C functions of the profile find it from their
 * lua_State. It must outlive the Lua state.
 *
 * Lua is built as C: the C functions of the profile raise errors with lua_error only, and they
 * never keep C++ objects with non-trivial destructors alive across a call that can raise.
 *
 * Host code with C++ objects (sol2 bindings, the set-up of an API) runs in native mode (see
 * LuaEngine::guard() and LuaEngine::run_native()): the memory limit does not refuse its
 * allocations, an allocation over the limit records the memory limit abort instead, which is
 * raised when the host code has returned to Lua.
 */
class Sandbox
{
public:
    explicit Sandbox(LuaEngine::PipelineOptions options);

    /// lua_Alloc of the state; `user_data` is the Sandbox.
    static void*
    allocate(void* user_data, void* block, std::size_t old_size, std::size_t new_size) noexcept;

    /// The Sandbox of a state created with Sandbox::allocate.
    static Sandbox& of(lua_State* L);

    /// Installs the profile into a state that already has the common sandbox.
    void install(lua_State* L);

    /// Checks cancellation, deadline and the memory limit. A new abort makes every following
    /// instruction raise.
    AbortReason poll(lua_State* L);

    /// The abort reason, including a memory limit refusal that Lua did not recover from and that
    /// no poll has settled yet.
    AbortReason abort_reason() const
    {
        return m_abort == AbortReason::None && m_refusal.pending ?
            AbortReason::MemoryLimit :
            m_abort;
    }

    const LuaEngine::PipelineOptions& options() const
    {
        return m_options;
    }

    /// Message handler for protected calls into the profile: adds a traceback. It is safe to run
    /// at the memory limit and with hooks disabled (no Lua code, no C++ objects).
    static int message_handler(lua_State* L);

    /// Sets native mode (see the class comment) and returns the previous mode.
    bool set_native(bool native)
    {
        const bool previous = m_native;
        m_native            = native;
        return previous;
    }

    /// C closure of LuaEngine::guard(): calls upvalue 1 in a protected call in native mode, then
    /// raises its error or a pending abort from this frame, which has no C++ objects.
    static int guarded_call(lua_State* L);

    /// True if `bytes` more fit under the memory limit next to the Lua heap, after a full
    /// collection if needed; otherwise the run is aborted with AbortReason::MemoryLimit.
    bool reserve(std::uint64_t bytes);

    /// Raises the abort error if the run was already aborted (cheap, for function entries).
    static void raise_if_aborted(lua_State* L);
    /// Polls and raises the abort error if the run is aborted (for long loops).
    static void poll_or_raise(lua_State* L);
    /// Raises a Lua error if `size` exceeds the output limit; `what` names the function.
    static void check_output_size(lua_State* L, std::uint64_t size, const char* what);

private:
    static int raise_abort(lua_State* L, AbortReason reason);

    /// Makes the run aborted (the first reason wins) and every following instruction raise.
    /// Only sets fields, so it is safe inside the allocator.
    void set_abort(AbortReason reason);
    /// Turns a refusal that Lua did not recover from into the memory limit abort.
    void settle_refusal();
    /// Makes the count hook poll at the next instruction (safe inside the allocator).
    void request_poll();

    /// An allocation the memory limit refused. Lua runs an emergency collection and retries
    /// the same request; if the retry succeeds the refusal is forgotten, otherwise (a second
    /// refusal, another allocation instead of the retry, or a poll) the run is aborted.
    struct Refusal
    {
        bool pending{false};
        void* block{nullptr};
        std::size_t old_size{0};
        std::size_t new_size{0};
    };

    LuaEngine::PipelineOptions m_options;
    lua_State* m_state{nullptr};
    std::size_t m_memory_used{0};
    bool m_memory_limit_armed{false};
    bool m_native{false};
    Refusal m_refusal;
    bool m_poll_requested{false};
    AbortReason m_abort{AbortReason::None};
};

/// Message of the Lua error raised for an aborted run.
const char* abort_message(AbortReason reason);

/// Maximum size of a subject of the pattern functions and of a `json.decode` input.
constexpr std::size_t max_subject_size = std::size_t{16} * 1024 * 1024;

/// Registers the global `json` module.
void open_json(lua_State* L);
/// Registers the global `base64` module.
void open_base64(lua_State* L);

} // namespace Slic3r::Biz::Lua
