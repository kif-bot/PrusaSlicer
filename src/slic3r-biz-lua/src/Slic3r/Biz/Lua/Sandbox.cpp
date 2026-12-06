#include "Sandbox.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <utility>

namespace Slic3r::Biz::Lua {

namespace {

/// Number of Lua instructions between two checks of cancellation and deadline.
constexpr int hook_period = 10000;
/// Number of iterations of the table functions between two checks of cancellation and deadline.
constexpr lua_Integer table_poll_period = 0x10000;

void count_hook(lua_State* L, lua_Debug* /* debug */)
{
    const AbortReason reason = Sandbox::of(L).poll(L);
    if (reason != AbortReason::None) {
        // Level 0 is the running Lua function, the hook has no frame of its own.
        luaL_where(L, 0);
        lua_pushstring(L, abort_message(reason));
        lua_concat(L, 2);
        lua_error(L);
    }
}

/// Calls the function in upvalue 1 with all arguments and returns all its results.
int call_original(lua_State* L)
{
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

/// Name of the wrapped function for error messages (upvalue 2).
const char* wrapped_name(lua_State* L)
{
    return lua_tostring(L, lua_upvalueindex(2));
}

/// Replaces `table[name]` by `wrapper` with the original function and `display_name` as upvalues.
void wrap_field(
    lua_State* L,
    int table,
    const char* name,
    const char* display_name,
    lua_CFunction wrapper
)
{
    table = lua_absindex(L, table);
    lua_getfield(L, table, name);
    lua_pushstring(L, display_name);
    lua_pushcclosure(L, wrapper, 2);
    lua_setfield(L, table, name);
}

lua_Integer to_lua_size(std::uint64_t size)
{
    return static_cast<lua_Integer>(
        std::min<std::uint64_t>(size, static_cast<std::uint64_t>(LUA_MAXINTEGER))
    );
}

int set_metatable(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    if (lua_type(L, 2) == LUA_TTABLE) {
        // Finalizers run with hooks disabled, so neither the deadline nor cancellation could stop
        // them. Lua registers a finalizer only for a __gc field present at this call.
        lua_pushliteral(L, "__gc");
        const int gc_type = lua_rawget(L, 2);
        lua_pop(L, 1);
        if (gc_type != LUA_TNIL) {
            return luaL_error(L, "metatables with a __gc field are not allowed");
        }
    }
    return call_original(L);
}

/// Message handler of xpcall: runs the user handler (upvalue 1) unless the run is aborted.
int guarded_message_handler(lua_State* L)
{
    // The abort is raised from the count hook, and Lua calls the message handler before it leaves
    // the hook, with hooks disabled: an endless handler could not be stopped. The abort message is
    // passed on unchanged instead.
    if (Sandbox::of(L).abort_reason() != AbortReason::None) {
        lua_settop(L, 1);
        return 1;
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, 1);
    return 1;
}

int guarded_xpcall(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    lua_pushcclosure(L, guarded_message_handler, 1);
    lua_replace(L, 2);
    return call_original(L);
}

int collect_garbage(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    if (lua_type(L, 1) != LUA_TSTRING || std::strcmp(lua_tostring(L, 1), "count") != 0) {
        return luaL_error(L, "collectgarbage: only the \"count\" option is available");
    }
    lua_settop(L, 1);
    return call_original(L);
}

int random_seed(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    if (lua_isnone(L, 1)) {
        return luaL_error(L, "math.randomseed() needs a seed: the generator is seeded by the host");
    }
    return call_original(L);
}

int print(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    const int count = lua_gettop(L);
    luaL_Buffer buffer;
    luaL_buffinit(L, &buffer);
    for (int i = 1; i <= count; ++i) {
        if (i > 1) {
            luaL_addchar(&buffer, '\t');
        }
        luaL_tolstring(L, i, nullptr);
        luaL_addvalue(&buffer);
    }
    luaL_pushresult(&buffer);

    std::size_t size = 0;
    const char* text = lua_tolstring(L, -1, &size);
    const auto& log  = Sandbox::of(L).options().log;
    if (log) {
        try {
            log(std::string_view{text, size});
        } catch (...) {
            // Logging must not break the run.
        }
    }
    return 0;
}

/// string.find, string.match, string.gmatch: the matcher runs without hooks.
int guarded_pattern(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size = 0;
    luaL_checklstring(L, 1, &size);
    if (size > max_subject_size) {
        return luaL_error(
            L,
            "%s: subject of %I bytes exceeds the limit of %I bytes",
            wrapped_name(L),
            static_cast<LUAI_UACINT>(size),
            static_cast<LUAI_UACINT>(max_subject_size)
        );
    }
    return call_original(L);
}

int guarded_gsub(lua_State* L)
{
    guarded_pattern(L);
    Sandbox::check_output_size(L, lua_rawlen(L, 1), wrapped_name(L));
    return lua_gettop(L);
}

int guarded_rep(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size           = 0;
    std::size_t separator_size = 0;
    luaL_checklstring(L, 1, &size);
    const lua_Integer count = luaL_checkinteger(L, 2);
    luaL_optlstring(L, 3, "", &separator_size);
    if (count > 0 && size + separator_size > 0) {
        constexpr std::uint64_t max = std::numeric_limits<std::uint64_t>::max();
        const auto n                = static_cast<std::uint64_t>(count);
        std::uint64_t total         = max;
        if (size <= max / n && separator_size <= max / n) {
            const std::uint64_t strings    = size * n;
            const std::uint64_t separators = separator_size * (n - 1);
            if (strings <= max - separators) {
                total = strings + separators;
            }
        }
        Sandbox::check_output_size(L, total, wrapped_name(L));
    }
    return call_original(L);
}

// The table functions below mirror ltablib.c of Lua 5.4.8 (MIT license). Their loops run without
// hooks and the length operator can report a length far beyond the number of elements, so they
// check cancellation and deadline periodically.

constexpr int TabRead   = 1;
constexpr int TabWrite  = 2;
constexpr int TabLength = 4;

bool has_field(lua_State* L, const char* key, int n)
{
    lua_pushstring(L, key);
    return lua_rawget(L, -n) != LUA_TNIL;
}

void check_table(lua_State* L, int arg, int what)
{
    if (lua_type(L, arg) != LUA_TTABLE) {
        int n = 1;
        if (lua_getmetatable(L, arg)
            && (!(what & TabRead) || has_field(L, "__index", ++n))
            && (!(what & TabWrite) || has_field(L, "__newindex", ++n))
            && (!(what & TabLength) || has_field(L, "__len", ++n)))
        {
            lua_pop(L, n);
        } else {
            luaL_checktype(L, arg, LUA_TTABLE);
        }
    }
}

lua_Integer table_length(lua_State* L, int arg, int what)
{
    check_table(L, arg, what | TabLength);
    return luaL_len(L, arg);
}

void poll_periodically(lua_State* L, lua_Integer& iterations)
{
    if (++iterations % table_poll_period == 0) {
        Sandbox::poll_or_raise(L);
    }
}

int table_insert(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    lua_Integer end      = table_length(L, 1, TabRead | TabWrite);
    end                  = luaL_intop(+, end, 1);
    lua_Integer position = 0;
    switch (lua_gettop(L)) {
    case 2:
        position = end;
        break;
    case 3: {
        position = luaL_checkinteger(L, 2);
        luaL_argcheck(
            L,
            static_cast<lua_Unsigned>(position) - 1u < static_cast<lua_Unsigned>(end),
            2,
            "position out of bounds"
        );
        lua_Integer iterations = 0;
        for (lua_Integer i = end; i > position; --i) {
            poll_periodically(L, iterations);
            lua_geti(L, 1, i - 1);
            lua_seti(L, 1, i);
        }
        break;
    }
    default:
        return luaL_error(L, "wrong number of arguments to 'insert'");
    }
    lua_seti(L, 1, position);
    return 0;
}

int table_remove(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    const lua_Integer size = table_length(L, 1, TabRead | TabWrite);
    lua_Integer position   = luaL_optinteger(L, 2, size);
    if (position != size) {
        luaL_argcheck(
            L,
            static_cast<lua_Unsigned>(position) - 1u <= static_cast<lua_Unsigned>(size),
            2,
            "position out of bounds"
        );
    }
    lua_geti(L, 1, position);
    lua_Integer iterations = 0;
    for (; position < size; ++position) {
        poll_periodically(L, iterations);
        lua_geti(L, 1, position + 1);
        lua_seti(L, 1, position);
    }
    lua_pushnil(L);
    lua_seti(L, 1, position);
    return 1;
}

int table_move(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    const lua_Integer first  = luaL_checkinteger(L, 2);
    const lua_Integer last   = luaL_checkinteger(L, 3);
    const lua_Integer target = luaL_checkinteger(L, 4);
    const int destination    = !lua_isnoneornil(L, 5) ? 5 : 1;
    check_table(L, 1, TabRead);
    check_table(L, destination, TabWrite);
    if (last >= first) {
        luaL_argcheck(
            L,
            first > 0 || last < LUA_MAXINTEGER + first,
            3,
            "too many elements to move"
        );
        const lua_Integer count = last - first + 1;
        luaL_argcheck(L, target <= LUA_MAXINTEGER - count + 1, 4, "destination wrap around");
        lua_Integer iterations = 0;
        if (target > last
            || target <= first
            || (destination != 1 && !lua_compare(L, 1, destination, LUA_OPEQ)))
        {
            for (lua_Integer i = 0; i < count; ++i) {
                poll_periodically(L, iterations);
                lua_geti(L, 1, first + i);
                lua_seti(L, destination, target + i);
            }
        } else {
            for (lua_Integer i = count - 1; i >= 0; --i) {
                poll_periodically(L, iterations);
                lua_geti(L, 1, first + i);
                lua_seti(L, destination, target + i);
            }
        }
    }
    lua_pushvalue(L, destination);
    return 1;
}

} // namespace

const char* abort_message(AbortReason reason)
{
    switch (reason) {
    case AbortReason::Cancelled:
        return "the plugin run was cancelled";
    case AbortReason::Timeout:
        return "the plugin run exceeded its time limit";
    case AbortReason::None:
        break;
    }
    return "";
}

Sandbox::Sandbox(LuaEngine::PipelineOptions options) : m_options(std::move(options)) {}

void*
Sandbox::allocate(void* user_data, void* block, std::size_t old_size, std::size_t new_size) noexcept
{
    Sandbox& sandbox = *static_cast<Sandbox*>(user_data);
    // For a new block, old_size encodes the type of the object instead of a size.
    const std::size_t current_size = block == nullptr ? 0 : old_size;
    if (new_size == 0) {
        std::free(block);
        sandbox.m_memory_used -= current_size;
        return nullptr;
    }
    const std::size_t limit = sandbox.m_options.memory_limit;
    if (sandbox.m_memory_limit_armed
        && limit != 0
        && new_size > current_size
        && new_size - current_size > limit - std::min(limit, sandbox.m_memory_used))
    {
        return nullptr;
    }
    void* const result = std::realloc(block, new_size);
    if (result != nullptr) {
        sandbox.m_memory_used = sandbox.m_memory_used - current_size + new_size;
    }
    return result;
}

Sandbox& Sandbox::of(lua_State* L)
{
    void* user_data = nullptr;
    lua_getallocf(L, &user_data);
    return *static_cast<Sandbox*>(user_data);
}

void Sandbox::install(lua_State* L)
{
    lua_pushglobaltable(L);
    wrap_field(L, -1, "setmetatable", "setmetatable", set_metatable);
    wrap_field(L, -1, "collectgarbage", "collectgarbage", collect_garbage);
    wrap_field(L, -1, "xpcall", "xpcall", guarded_xpcall);
    lua_pushcfunction(L, print);
    lua_setfield(L, -2, "print");
    lua_pop(L, 1);

    lua_getglobal(L, "string");
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    wrap_field(L, -1, "rep", "string.rep", guarded_rep);
    wrap_field(L, -1, "find", "string.find", guarded_pattern);
    wrap_field(L, -1, "match", "string.match", guarded_pattern);
    wrap_field(L, -1, "gmatch", "string.gmatch", guarded_pattern);
    wrap_field(L, -1, "gsub", "string.gsub", guarded_gsub);
    lua_pop(L, 1);

    lua_getglobal(L, "table");
    lua_pushcfunction(L, table_insert);
    lua_setfield(L, -2, "insert");
    lua_pushcfunction(L, table_remove);
    lua_setfield(L, -2, "remove");
    lua_pushcfunction(L, table_move);
    lua_setfield(L, -2, "move");
    lua_pop(L, 1);

    lua_getglobal(L, "math");
    lua_getfield(L, -1, "randomseed");
    lua_pushinteger(L, static_cast<lua_Integer>(m_options.random_seed));
    lua_pushinteger(L, 0);
    lua_call(L, 2, 0);
    wrap_field(L, -1, "randomseed", "math.randomseed", random_seed);
    lua_pop(L, 1);

    open_json(L);
    open_base64(L);

    lua_sethook(L, &count_hook, LUA_MASKCOUNT, hook_period);
    m_memory_limit_armed = true;
}

AbortReason Sandbox::poll(lua_State* L)
{
    if (m_abort != AbortReason::None) {
        return m_abort;
    }
    AbortReason reason = AbortReason::None;
    if (m_options.cancel_requested) {
        try {
            if (m_options.cancel_requested()) {
                reason = AbortReason::Cancelled;
            }
        } catch (...) {
            reason = AbortReason::Cancelled;
        }
    }
    if (reason == AbortReason::None
        && m_options.deadline
        && std::chrono::steady_clock::now() >= *m_options.deadline)
    {
        reason = AbortReason::Timeout;
    }
    if (reason != AbortReason::None) {
        m_abort = reason;
        // Sticky: raise again after every instruction, so pcall/xpcall cannot swallow the abort.
        lua_sethook(L, &count_hook, LUA_MASKCOUNT, 1);
    }
    return m_abort;
}

int Sandbox::raise_abort(lua_State* L, AbortReason reason)
{
    return luaL_error(L, "%s", abort_message(reason));
}

void Sandbox::raise_if_aborted(lua_State* L)
{
    const AbortReason reason = of(L).m_abort;
    if (reason != AbortReason::None) {
        raise_abort(L, reason);
    }
}

void Sandbox::poll_or_raise(lua_State* L)
{
    const AbortReason reason = of(L).poll(L);
    if (reason != AbortReason::None) {
        raise_abort(L, reason);
    }
}

void Sandbox::check_output_size(lua_State* L, std::uint64_t size, const char* what)
{
    const std::uint64_t limit = of(L).m_options.output_limit;
    if (limit != 0 && size > limit) {
        luaL_error(
            L,
            "%s: result of %I bytes exceeds the output limit of %I bytes",
            what,
            static_cast<LUAI_UACINT>(to_lua_size(size)),
            static_cast<LUAI_UACINT>(to_lua_size(limit))
        );
    }
}

} // namespace Slic3r::Biz::Lua
