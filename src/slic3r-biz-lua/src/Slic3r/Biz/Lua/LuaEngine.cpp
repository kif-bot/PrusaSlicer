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
    m_sandbox->install(m_state.lua_state());
}

LuaEngine::~LuaEngine() = default;

void LuaEngine::open_registry(const LuaRegistry& registry)
{
    registry(*this);
}

sol::protected_function_result LuaEngine::run_script(const std::string& source)
{
    return m_state.script(source);
}

sol::protected_function_result LuaEngine::run_file(const std::string& file_path)
{
    boost::nowide::ifstream file(file_path);
    if (!file.is_open()) {
        throw LuaException(fmt::format("Could not open file: {}", file_path));
    }

    std::stringstream buffer;
    buffer << file.rdbuf();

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
