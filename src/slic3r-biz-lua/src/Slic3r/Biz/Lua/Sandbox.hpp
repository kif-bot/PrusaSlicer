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

    /// Checks cancellation and deadline. A new abort makes every following instruction raise.
    AbortReason poll(lua_State* L);

    AbortReason abort_reason() const
    {
        return m_abort;
    }

    const LuaEngine::PipelineOptions& options() const
    {
        return m_options;
    }

    /// Message handler for protected calls into the profile: adds a traceback. It is safe to run
    /// at the memory limit and with hooks disabled (no Lua code, no C++ objects).
    static int message_handler(lua_State* L);

    /// Raises the abort error if the run was already aborted (cheap, for function entries).
    static void raise_if_aborted(lua_State* L);
    /// Polls and raises the abort error if the run is aborted (for long loops).
    static void poll_or_raise(lua_State* L);
    /// Raises a Lua error if `size` exceeds the output limit; `what` names the function.
    static void check_output_size(lua_State* L, std::uint64_t size, const char* what);

private:
    static int raise_abort(lua_State* L, AbortReason reason);

    LuaEngine::PipelineOptions m_options;
    std::size_t m_memory_used{0};
    bool m_memory_limit_armed{false};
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
