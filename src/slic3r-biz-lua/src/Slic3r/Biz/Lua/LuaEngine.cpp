#include "Slic3r/Biz/Lua/LuaEngine.hpp"

#include "Slic3r/Biz/Lua/LuaException.hpp"
#include "Sandbox.hpp"

#include <boost/nowide/fstream.hpp>
#include <fmt/format.h>

#include <cstdio>
#include <exception>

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

/// Panic handler of the pipeline profile. An unprotected error is a bug of the host: report it
/// and return, so Lua aborts. Throwing (as sol2's handler does) would unwind through C frames.
int pipeline_panic(lua_State* L)
{
    const char* message = lua_tostring(L, -1);
    std::fprintf(
        stderr,
        "Unprotected Lua error in the pipeline profile: %s\n",
        message != nullptr ? message : "(error object is not a string)"
    );
    std::fflush(stderr);
    return 0;
}

struct NativeBody
{
    const std::function<void()>* body;
    std::exception_ptr error;
};

int run_native_body(lua_State* L)
{
    NativeBody& native = *static_cast<NativeBody*>(lua_touserdata(L, 1));
    try {
        (*native.body)();
    } catch (...) {
        native.error = std::current_exception();
    }
    return 0;
}

std::string error_text(lua_State* L)
{
    const char* message = lua_tostring(L, -1);
    return message != nullptr ? message : "(error object is not a string)";
}

} // namespace

LuaEngine::LuaEngine()
{
    open_common_sandbox(m_state);
}

LuaEngine::LuaEngine(PipelineOptions options) :
    m_sandbox(std::make_unique<Sandbox>(std::move(options))),
    m_state(&pipeline_panic, &Sandbox::allocate, m_sandbox.get())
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

AbortReason LuaEngine::poll()
{
    return m_sandbox ? m_sandbox->poll(m_state.lua_state()) : AbortReason::None;
}

namespace {

/// Native mode for a scope (RAII is fine: Lua errors never cross these scopes, the calls inside
/// are protected).
class NativeScope
{
public:
    NativeScope(Sandbox* sandbox, const bool native) :
        m_sandbox(sandbox),
        m_previous(sandbox != nullptr && sandbox->set_native(native))
    {}

    ~NativeScope()
    {
        if (m_sandbox != nullptr) {
            m_sandbox->set_native(m_previous);
        }
    }

    NativeScope(const NativeScope&)            = delete;
    NativeScope& operator=(const NativeScope&) = delete;

private:
    Sandbox* m_sandbox;
    bool m_previous;
};

} // namespace

sol::table LuaEngine::globals()
{
    lua_State* L = m_state.lua_state();
    const NativeScope native(m_sandbox.get(), true);
    if (lua_checkstack(L, 1) == 0) {
        throw LuaException("The Lua stack is full");
    }
    lua_pushglobaltable(L);
    sol::table table(L, -1);
    lua_pop(L, 1);
    return table;
}

sol::object LuaEngine::guard(const sol::object& function)
{
    if (!m_sandbox) {
        throw LuaException("guard() needs the pipeline profile");
    }
    lua_State* L = m_state.lua_state();
    const NativeScope native(m_sandbox.get(), true);
    if (lua_checkstack(L, 1) == 0) {
        throw LuaException("The Lua stack is full");
    }
    function.push(L);
    lua_pushcclosure(L, &Sandbox::guarded_call, 1);
    sol::object guarded(L, -1);
    lua_pop(L, 1);
    return guarded;
}

void LuaEngine::run_native(const std::function<void()>& body)
{
    lua_State* L = m_state.lua_state();
    NativeBody native{&body, nullptr};
    int status = LUA_OK;
    {
        const NativeScope scope(m_sandbox.get(), true);
        if (lua_checkstack(L, 2) == 0) {
            throw LuaException("The Lua stack is full");
        }
        lua_pushcfunction(L, &run_native_body);
        lua_pushlightuserdata(L, &native);
        status = lua_pcall(L, 1, 0, 0);
        if (status != LUA_OK) {
            const std::string message = error_text(L);
            lua_pop(L, 1);
            throw LuaException(message);
        }
    }
    if (native.error) {
        std::rethrow_exception(native.error);
    }
}

std::optional<std::string> LuaEngine::
    call(const sol::object& function, const std::vector<sol::object>& args, sol::object* result)
{
    lua_State* L = m_state.lua_state();
    const NativeScope native(m_sandbox.get(), true);
    if (lua_checkstack(L, int(args.size()) + 2) == 0) {
        return std::string{"stack overflow"};
    }
    const int base = lua_gettop(L);
    lua_pushcfunction(L, &Sandbox::message_handler);
    function.push(L);
    for (const sol::object& arg : args) {
        arg.push(L);
    }
    int status = LUA_OK;
    {
        const NativeScope enforced(m_sandbox.get(), false);
        status = lua_pcall(L, int(args.size()), result != nullptr ? 1 : 0, base + 1);
    }
    std::optional<std::string> error;
    if (status != LUA_OK) {
        error = error_text(L);
    } else if (result != nullptr) {
        *result = sol::object(L, -1);
    }
    lua_settop(L, base);
    return error;
}

LuaEngine::LoadResult LuaEngine::load(const std::string& source, const std::string& chunk_name)
{
    lua_State* L = m_state.lua_state();
    const NativeScope native(m_sandbox.get(), true);
    if (lua_checkstack(L, 1) == 0) {
        return {sol::object{}, "stack overflow"};
    }
    int status = LUA_OK;
    {
        // lua_load is a protected call.
        const NativeScope enforced(m_sandbox.get(), false);
        status = luaL_loadbufferx(L, source.data(), source.size(), chunk_name.c_str(), "t");
    }
    LoadResult result;
    if (status == LUA_OK) {
        result.function = sol::object(L, -1);
    } else {
        result.error = error_text(L);
    }
    lua_pop(L, 1);
    return result;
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

void LuaEngine::reserve_memory(const std::uint64_t bytes)
{
    if (m_sandbox && !m_sandbox->reserve(bytes)) {
        throw LuaException(abort_message(AbortReason::MemoryLimit));
    }
}

void LuaEngine::check_output_size(const std::uint64_t size, const std::string_view what) const
{
    if (!m_sandbox) {
        return;
    }
    const std::uint64_t limit = m_sandbox->options().output_limit;
    if (limit != 0 && size > limit) {
        throw LuaException(
            fmt::format(
                "{}: result of {} bytes exceeds the output limit of {} bytes",
                what,
                size,
                limit
            )
        );
    }
}

} // namespace Slic3r::Biz::Lua
