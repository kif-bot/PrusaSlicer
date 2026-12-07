#include "Slic3r/Biz/Lua/LuaEngine.hpp"

#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Sandbox.hpp"

#include <boost/nowide/fstream.hpp>
#include <fmt/format.h>

namespace Slic3r::Biz::Lua {

namespace {
void ban_keys(sol::state& state, std::initializer_list<std::string_view> keys)
{
    for (const auto key : keys) {
        state[key] = sol::lua_nil;
    }
}

void open_common_sandbox(sol::state& state)
{
    state.open_libraries(sol::lib::base, sol::lib::table, sol::lib::math, sol::lib::string);
    ban_keys(state, {"dofile", "loadfile", "load"});
    sol::function orig_setmetatable = state["setmetatable"];
    sol::function orig_getmetatable = state["getmetatable"];
    state["setmetatable"] =
        [orig_setmetatable](const sol::object& target, const sol::object& new_meta)
    {
        if (target.get_type() != sol::type::table) {
            throw sol::error("Invalid metadata target");
        }
        return orig_setmetatable(target, new_meta);
    };
    state["getmetatable"] = [orig_getmetatable](const sol::object& target)
    {
        if (target.get_type() != sol::type::table) {
            throw sol::error("Invalid metadata target");
        }
        return orig_getmetatable(target);
    };
}
} // namespace

LuaEngine::LuaEngine()
{
    open_common_sandbox(m_state);
}

LuaEngine::LuaEngine(PipelineOptions options) :
    m_sandbox(std::make_unique<Sandbox>(std::move(options))),
    m_state(sol::default_at_panic, &Sandbox::allocate, m_sandbox.get())
{
    open_common_sandbox(m_state);
    lua_State* L = m_state.lua_state();
    m_sandbox->install(L);
    lua_pushcfunction(L, &Sandbox::message_handler);
    m_message_handler = sol::reference(L, -1);
    lua_pop(L, 1);
}

LuaEngine::~LuaEngine() = default;

void LuaEngine::open_registry(const LuaRegistry& registry)
{
    registry(*this);
}

sol::protected_function_result LuaEngine::run_script(const std::string& source)
{
    if (m_sandbox) {
        throw_if_aborted();
        return run_pipeline_chunk(load_pipeline_chunk(source, {}));
    }
    return m_state.script(source);
}

sol::protected_function_result
LuaEngine::run_script(const std::string& source, const std::string& chunk_name)
{
    if (m_sandbox) {
        throw_if_aborted();
        return run_pipeline_chunk(load_pipeline_chunk(source, chunk_name));
    }
    return m_state.script(source, chunk_name);
}

sol::function
LuaEngine::load_pipeline_chunk(const std::string& source, const std::string& chunk_name)
{
    sol::load_result loaded =
        chunk_name.empty() ? m_state.load(source) : m_state.load(source, chunk_name);
    if (!loaded.valid()) {
        sol::error error = loaded;
        throw error;
    }
    // A reference: the load result pops its stack slot when it is destroyed.
    return loaded.get<sol::function>();
}

sol::protected_function_result LuaEngine::run_pipeline_chunk(sol::function chunk)
{
    // A run that was cancelled or reached its deadline before it started, or while it ran but
    // before the first poll of the count hook, must not count as finished.
    throw_if_aborted();
    sol::protected_function function(std::move(chunk), m_message_handler);
    sol::protected_function_result result = function();
    throw_if_aborted();
    if (!result.valid()) {
        sol::error error = result;
        throw error;
    }
    return result;
}

sol::protected_function_result LuaEngine::run_file(const std::string& file_path)
{
    if (m_sandbox) {
        // Before the file is read and compiled: a cancelled run must not be reported as a
        // missing file or a syntax error.
        throw_if_aborted();
    }

    boost::nowide::ifstream file(file_path);
    if (!file.is_open()) {
        throw LuaException(fmt::format("Could not open file: {}", file_path));
    }

    std::stringstream buffer;
    buffer << file.rdbuf();

    if (m_sandbox) {
        return run_pipeline_chunk(load_pipeline_chunk(buffer.str(), "@" + file_path));
    }

    // prepend @ to file_path so lua error reporting will treat this as file
    sol::load_result loaded_chunk = m_state.load(buffer.str(), "@" + file_path);
    if (!loaded_chunk.valid()) {
        sol::error err = loaded_chunk;
        throw LuaException(
            fmt::format("Syntax Error in module '%s': %s", file_path.c_str(), err.what())
        );
    }

    sol::protected_function_result result = loaded_chunk();
    return result;
}

std::string LuaEngine::resolve_file(const std::string& path) const
{
    return m_path_resolver ? m_path_resolver(path) : "";
}

const LuaEngine::FilePathResolveFn& LuaEngine::path_resolver() const
{
    return m_path_resolver;
}

void LuaEngine::set_path_resolver(FilePathResolveFn&& resolver)
{
    m_path_resolver = resolver;
}

AbortReason LuaEngine::abort_reason() const
{
    return m_sandbox ? m_sandbox->abort_reason() : AbortReason::None;
}

void LuaEngine::throw_if_aborted()
{
    if (!m_sandbox) {
        return;
    }
    const AbortReason reason = m_sandbox->poll(m_state.lua_state());
    if (reason != AbortReason::None) {
        throw LuaException(abort_message(reason));
    }
}

} // namespace Slic3r::Biz::Lua
