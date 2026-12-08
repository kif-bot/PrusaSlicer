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

/// Registers the original function on the top of the stack for the names in argument errors.
///
/// The wrappers call the original from C, and luaL_argerror names a C function called from C by
/// looking it up in the table of loaded modules (without that it reports '?'). A function stored
/// as `_G.<library>.<function>` there is reported as `<library>.<function>`, as stock Lua names
/// `string.format` passed to `pcall`. The table is not reachable from the profile (there is no
/// package or debug library). Names without a library are not registered.
void register_original(lua_State* L, const char* display_name)
{
    const char* dot = std::strchr(display_name, '.');
    if (dot == nullptr) {
        return;
    }
    const int original = lua_gettop(L);
    luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    lua_pushliteral(L, "_G.");
    lua_pushlstring(L, display_name, static_cast<std::size_t>(dot - display_name));
    lua_concat(L, 2);
    luaL_getsubtable(L, original + 1, lua_tostring(L, -1));
    lua_pushvalue(L, original);
    lua_setfield(L, -2, dot + 1);
    lua_settop(L, original);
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
    register_original(L, display_name);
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

// setmetatable and getmetatable of the common sandbox accept tables only. The common sandbox
// implements that restriction with sol lambdas, which keep C++ objects alive across Lua calls that
// can raise; the profile uses these C functions instead (lbaselib.c of Lua 5.4.8 plus the check).

void check_metatable_target(lua_State* L)
{
    if (lua_type(L, 1) != LUA_TTABLE) {
        luaL_error(L, "Invalid metadata target");
    }
}

int set_metatable(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    check_metatable_target(L);
    const int type = lua_type(L, 2);
    luaL_argexpected(L, type == LUA_TNIL || type == LUA_TTABLE, 2, "nil or table");
    if (type == LUA_TTABLE) {
        // Finalizers run with hooks disabled, so neither the deadline nor cancellation could stop
        // them. Lua registers a finalizer only for a __gc field present at this call.
        lua_pushliteral(L, "__gc");
        const int gc_type = lua_rawget(L, 2);
        lua_pop(L, 1);
        if (gc_type != LUA_TNIL) {
            return luaL_error(L, "metatables with a __gc field are not allowed");
        }
    }
    if (luaL_getmetafield(L, 1, "__metatable") != LUA_TNIL) {
        return luaL_error(L, "cannot change a protected metatable");
    }
    lua_settop(L, 2);
    lua_setmetatable(L, 1);
    return 1;
}

int get_metatable(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    check_metatable_target(L);
    if (!lua_getmetatable(L, 1)) {
        lua_pushnil(L);
        return 1;
    }
    // Either the __metatable field (if present) or the metatable.
    luaL_getmetafield(L, 1, "__metatable");
    return 1;
}

/// tostring without addresses: values with a __tostring metamethod, strings, numbers, booleans
/// and nil convert as in Lua; tables, functions, userdata and threads convert to their __name or
/// type name, without the address Lua appends (it differs between runs).
const char* stable_tolstring(lua_State* L, int index, std::size_t* size)
{
    index = lua_absindex(L, index);
    if (luaL_getmetafield(L, index, "__tostring") != LUA_TNIL) {
        lua_pop(L, 1);
        return luaL_tolstring(L, index, size);
    }
    switch (lua_type(L, index)) {
    case LUA_TTABLE:
    case LUA_TFUNCTION:
    case LUA_TUSERDATA:
    case LUA_TLIGHTUSERDATA:
    case LUA_TTHREAD: {
        const int name_type = luaL_getmetafield(L, index, "__name");
        if (name_type != LUA_TSTRING) {
            if (name_type != LUA_TNIL) {
                lua_pop(L, 1);
            }
            lua_pushstring(L, luaL_typename(L, index));
        }
        return lua_tolstring(L, -1, size);
    }
    default:
        return luaL_tolstring(L, index, size);
    }
}

bool has_address(lua_State* L, int index)
{
    switch (lua_type(L, index)) {
    case LUA_TTABLE:
    case LUA_TFUNCTION:
    case LUA_TUSERDATA:
    case LUA_TLIGHTUSERDATA:
    case LUA_TTHREAD:
        if (luaL_getmetafield(L, index, "__tostring") != LUA_TNIL) {
            lua_pop(L, 1);
            return false;
        }
        return true;
    default:
        return false;
    }
}

int stable_tostring(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    luaL_checkany(L, 1);
    stable_tolstring(L, 1, nullptr);
    return 1;
}

/// string.format: `%p` is rejected and `%s` converts values with addresses like tostring.
int guarded_format(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size   = 0;
    const char* format = luaL_checklstring(L, 1, &size);
    int argument       = 1;
    for (std::size_t i = 0; i < size; ++i) {
        if (format[i] != '%') {
            continue;
        }
        if (++i < size && format[i] == '%') {
            continue;
        }
        ++argument;
        while (
            i < size
            && (std::strchr("-+ #0.", format[i]) != nullptr
                || (format[i] >= '0' && format[i] <= '9'))
            && format[i] != '\0'
        )
        {
            ++i;
        }
        if (i >= size) {
            break; // the original reports the invalid conversion
        }
        if (format[i] == 'p') {
            return luaL_error(
                L,
                "string.format: '%%p' is not available, addresses differ between runs"
            );
        }
        if (format[i] == 's' && argument <= lua_gettop(L) && has_address(L, argument)) {
            stable_tolstring(L, argument, nullptr);
            lua_replace(L, argument);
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
        stable_tolstring(L, i, nullptr);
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

/// Checks the subject of a pattern function: the matcher runs without hooks.
void check_subject(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size = 0;
    luaL_checklstring(L, 1, &size);
    if (size > max_subject_size) {
        luaL_error(
            L,
            "%s: subject of %I bytes exceeds the limit of %I bytes",
            wrapped_name(L),
            static_cast<LUAI_UACINT>(size),
            static_cast<LUAI_UACINT>(max_subject_size)
        );
    }
}

/// Checks the string results (captures) at stack indices from `first` against the output limit.
int check_string_results(lua_State* L, int first, const char* name)
{
    const int top = lua_gettop(L);
    for (int i = first; i <= top; ++i) {
        if (lua_type(L, i) == LUA_TSTRING) {
            Sandbox::check_output_size(L, lua_rawlen(L, i), name);
        }
    }
    return top - first + 1;
}

/// string.find and string.match.
int guarded_pattern(lua_State* L)
{
    check_subject(L);
    call_original(L);
    return check_string_results(L, 1, wrapped_name(L));
}

/// Iterator returned by string.gmatch: the original iterator (upvalue 1) and the name (upvalue 2).
int guarded_gmatch_step(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    lua_settop(L, 0);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_call(L, 0, LUA_MULTRET);
    return check_string_results(L, 1, wrapped_name(L));
}

int guarded_gmatch(lua_State* L)
{
    check_subject(L);
    call_original(L);
    lua_settop(L, 1);
    lua_pushvalue(L, lua_upvalueindex(2));
    lua_pushcclosure(L, guarded_gmatch_step, 2);
    return 1;
}

int guarded_gsub(lua_State* L)
{
    check_subject(L);
    call_original(L);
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
// hooks and the length operator can report a length far beyond the number of elements (and
// __index/__newindex can be C functions that neither allocate nor run Lua code), so they check
// cancellation and deadline periodically.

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

void concat_field(lua_State* L, luaL_Buffer& buffer, lua_Integer i)
{
    lua_geti(L, 1, i);
    if (!lua_isstring(L, -1)) {
        luaL_error(
            L,
            "invalid value (%s) at index %I in table for 'concat'",
            luaL_typename(L, -1),
            static_cast<LUAI_UACINT>(i)
        );
    }
    luaL_addvalue(&buffer);
}

int table_concat(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    lua_Integer last           = table_length(L, 1, TabRead);
    std::size_t separator_size = 0;
    const char* separator      = luaL_optlstring(L, 2, "", &separator_size);
    lua_Integer i              = luaL_optinteger(L, 3, 1);
    last                       = luaL_optinteger(L, 4, last);
    luaL_Buffer buffer;
    luaL_buffinit(L, &buffer);
    lua_Integer iterations = 0;
    for (; i < last; ++i) {
        poll_periodically(L, iterations);
        concat_field(L, buffer, i);
        luaL_addlstring(&buffer, separator, separator_size);
    }
    if (i == last) {
        concat_field(L, buffer, i);
    }
    luaL_pushresult(&buffer);
    return 1;
}

// table.sort: the quicksort of ltablib.c with periodic polling. ltablib.c picks a pivot from
// clock() and time() after a badly unbalanced partition, so the order of equal elements could
// differ between runs; the profile uses a fixed pseudo-random sequence instead.

using SortIndex = unsigned int;

/// Arrays larger than this may use pseudo-random pivots.
constexpr SortIndex random_pivot_limit = 100u;

struct SortState
{
    lua_Integer iterations{0};
};

void sort_set2(lua_State* L, SortIndex i, SortIndex j)
{
    lua_seti(L, 1, i);
    lua_seti(L, 1, j);
}

bool sort_less(lua_State* L, SortState& state, int a, int b)
{
    poll_periodically(L, state.iterations);
    if (lua_isnil(L, 2)) {
        return lua_compare(L, a, b, LUA_OPLT) != 0;
    }
    lua_pushvalue(L, 2);
    lua_pushvalue(L, a - 1);
    lua_pushvalue(L, b - 2);
    lua_call(L, 2, 1);
    const bool result = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return result;
}

SortIndex sort_partition(lua_State* L, SortState& state, SortIndex lo, SortIndex up)
{
    SortIndex i = lo;
    SortIndex j = up - 1;
    for (;;) {
        while ((void) lua_geti(L, 1, ++i), sort_less(L, state, -1, -2)) {
            if (i == up - 1) {
                luaL_error(L, "invalid order function for sorting");
            }
            lua_pop(L, 1);
        }
        while ((void) lua_geti(L, 1, --j), sort_less(L, state, -3, -1)) {
            if (j < i) {
                luaL_error(L, "invalid order function for sorting");
            }
            lua_pop(L, 1);
        }
        if (j < i) {
            lua_pop(L, 1);
            sort_set2(L, up - 1, i);
            return i;
        }
        sort_set2(L, i, j);
    }
}

SortIndex choose_pivot(SortIndex lo, SortIndex up, unsigned int random)
{
    const SortIndex quarter = (up - lo) / 4;
    return random % (quarter * 2) + (lo + quarter);
}

unsigned int next_random_pivot(unsigned int random)
{
    // A fixed, never zero sequence (xorshift).
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return random != 0 ? random : 0x2545f491u;
}

void sort_range(lua_State* L, SortState& state, SortIndex lo, SortIndex up, unsigned int random)
{
    while (lo < up) {
        lua_geti(L, 1, lo);
        lua_geti(L, 1, up);
        if (sort_less(L, state, -1, -2)) {
            sort_set2(L, lo, up);
        } else {
            lua_pop(L, 2);
        }
        if (up - lo == 1) {
            return;
        }
        SortIndex p = up - lo < random_pivot_limit || random == 0 ?
            (lo + up) / 2 :
            choose_pivot(lo, up, random);
        lua_geti(L, 1, p);
        lua_geti(L, 1, lo);
        if (sort_less(L, state, -2, -1)) {
            sort_set2(L, p, lo);
        } else {
            lua_pop(L, 1);
            lua_geti(L, 1, up);
            if (sort_less(L, state, -1, -2)) {
                sort_set2(L, p, up);
            } else {
                lua_pop(L, 2);
            }
        }
        if (up - lo == 2) {
            return;
        }
        lua_geti(L, 1, p);
        lua_pushvalue(L, -1);
        lua_geti(L, 1, up - 1);
        sort_set2(L, p, up - 1);
        p           = sort_partition(L, state, lo, up);
        SortIndex n = 0;
        if (p - lo < up - p) {
            sort_range(L, state, lo, p - 1, random);
            n  = p - lo;
            lo = p + 1;
        } else {
            sort_range(L, state, p + 1, up, random);
            n  = up - p;
            up = p - 1;
        }
        if ((up - lo) / 128 > n) {
            random = next_random_pivot(random == 0 ? 0x9e3779b9u : random);
        }
    }
}

int table_sort(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    const lua_Integer n = table_length(L, 1, TabRead | TabWrite);
    if (n > 1) {
        luaL_argcheck(L, n < std::numeric_limits<int>::max(), 1, "array too big");
        if (!lua_isnoneornil(L, 2)) {
            luaL_checktype(L, 2, LUA_TFUNCTION);
        }
        lua_settop(L, 2);
        SortState state;
        sort_range(L, state, 1, static_cast<SortIndex>(n), 0);
    }
    return 0;
}

} // namespace

const char* abort_message(AbortReason reason)
{
    switch (reason) {
    case AbortReason::Cancelled:
        return "the plugin run was cancelled";
    case AbortReason::Timeout:
        return "the plugin run exceeded its time limit";
    case AbortReason::MemoryLimit:
        return "the plugin run exceeded its memory limit";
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
        if (sandbox.m_native) {
            // Host code with C++ objects: a refusal would make Lua raise across them. The
            // allocation succeeds and the abort is raised when the host code returns to Lua.
            sandbox.set_abort(AbortReason::MemoryLimit);
            void* const result = std::realloc(block, new_size);
            if (result != nullptr) {
                sandbox.m_memory_used = sandbox.m_memory_used - current_size + new_size;
            }
            return result;
        }
        // Never raise here: Lua calls the allocator from places that cannot handle an error.
        // Lua reacts to the refusal (an emergency collection and a retry of the same request,
        // or its own memory error); the abort is raised later by the count hook, the entry
        // checks of the profile functions and the checks at the end of the run.
        Refusal& refusal = sandbox.m_refusal;
        if (refusal.pending) {
            sandbox.set_abort(AbortReason::MemoryLimit);
        } else {
            refusal = {true, block, old_size, new_size};
            // Some callers do not retry (luaL_Buffer grows its box with a direct call of the
            // allocator and raises an ordinary error): poll at the next instruction, so code
            // after a pcall does not run before the refusal is settled.
            sandbox.request_poll();
        }
        return nullptr;
    }
    if (sandbox.m_refusal.pending && new_size > current_size) {
        const Refusal& refusal = sandbox.m_refusal;
        if (refusal.block != block || refusal.old_size != old_size || refusal.new_size != new_size)
        {
            // Not the retry: Lua gave up on the refused request.
            sandbox.set_abort(AbortReason::MemoryLimit);
        }
        sandbox.m_refusal.pending = false;
    }
    void* const result = std::realloc(block, new_size);
    if (result != nullptr) {
        sandbox.m_memory_used = sandbox.m_memory_used - current_size + new_size;
    }
    return result;
}

int Sandbox::guarded_call(lua_State* L)
{
    Sandbox& sandbox = of(L);
    raise_if_aborted(L);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    const bool previous = sandbox.set_native(true);
    const int status    = lua_pcall(L, lua_gettop(L) - 1, LUA_MULTRET, 0);
    sandbox.set_native(previous);
    if (status != LUA_OK) {
        return lua_error(L);
    }
    raise_if_aborted(L);
    return lua_gettop(L);
}

int Sandbox::message_handler(lua_State* L)
{
    // Lua calls the handler inside the failing call; for an abort raised by the count hook that is
    // with hooks disabled. So it runs no Lua code (no __tostring), keeps no C++ objects alive, and
    // an allocation failure while building the traceback simply becomes a memory error.
    const char* message = lua_tostring(L, 1);
    if (message == nullptr) {
        message = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    }
    luaL_traceback(L, L, message, 1);
    return 1;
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
    lua_pushcfunction(L, set_metatable);
    lua_setfield(L, -2, "setmetatable");
    lua_pushcfunction(L, get_metatable);
    lua_setfield(L, -2, "getmetatable");
    lua_pushcfunction(L, stable_tostring);
    lua_setfield(L, -2, "tostring");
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
    wrap_field(L, -1, "gmatch", "string.gmatch", guarded_gmatch);
    wrap_field(L, -1, "format", "string.format", guarded_format);
    wrap_field(L, -1, "gsub", "string.gsub", guarded_gsub);
    lua_pop(L, 1);

    lua_getglobal(L, "table");
    lua_pushcfunction(L, table_insert);
    lua_setfield(L, -2, "insert");
    lua_pushcfunction(L, table_remove);
    lua_setfield(L, -2, "remove");
    lua_pushcfunction(L, table_move);
    lua_setfield(L, -2, "move");
    lua_pushcfunction(L, table_concat);
    lua_setfield(L, -2, "concat");
    lua_pushcfunction(L, table_sort);
    lua_setfield(L, -2, "sort");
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

    // sol2 calls the global default handler for protected calls; its own handler keeps a
    // std::string alive across luaL_traceback, which can raise at the memory limit. The engine
    // entry points pass the handler explicitly, so a plugin replacing this global affects only
    // other sol2 protected calls.
    lua_pushcfunction(L, &Sandbox::message_handler);
    lua_setglobal(L, sol::detail::default_handler_name());

    lua_sethook(L, &count_hook, LUA_MASKCOUNT, hook_period);
    m_state              = L;
    m_memory_limit_armed = true;
}

void Sandbox::set_abort(AbortReason reason)
{
    if (m_abort != AbortReason::None) {
        return;
    }
    m_abort = reason;
    // Sticky: raise again after every instruction, so pcall/xpcall cannot swallow the abort.
    lua_sethook(m_state, &count_hook, LUA_MASKCOUNT, 1);
}

void Sandbox::request_poll()
{
    if (m_abort == AbortReason::None) {
        m_poll_requested = true;
        lua_sethook(m_state, &count_hook, LUA_MASKCOUNT, 1);
    }
}

void Sandbox::settle_refusal()
{
    if (m_refusal.pending) {
        // A refusal that Lua neither retried successfully nor followed by another allocation:
        // the memory error it caused is part of this run.
        m_refusal.pending = false;
        set_abort(AbortReason::MemoryLimit);
    }
}

AbortReason Sandbox::poll(lua_State* /* L */)
{
    settle_refusal();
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
        set_abort(reason);
    } else if (m_poll_requested) {
        m_poll_requested = false;
        lua_sethook(m_state, &count_hook, LUA_MASKCOUNT, hook_period);
    }
    return m_abort;
}

bool Sandbox::reserve(std::uint64_t bytes)
{
    const std::size_t limit = m_options.memory_limit;
    const auto fits = [&] { return limit == 0 || bytes <= limit - std::min(limit, m_memory_used); };
    if (fits()) {
        return true;
    }
    // As Lua does before it refuses an allocation: garbage does not count. Plugins cannot set a
    // __gc metamethod, so no Lua code runs here.
    lua_gc(m_state, LUA_GCCOLLECT);
    if (fits()) {
        return true;
    }
    set_abort(AbortReason::MemoryLimit);
    return false;
}

int Sandbox::raise_abort(lua_State* L, AbortReason reason)
{
    return luaL_error(L, "%s", abort_message(reason));
}

void Sandbox::raise_if_aborted(lua_State* L)
{
    Sandbox& sandbox = of(L);
    sandbox.settle_refusal();
    const AbortReason reason = sandbox.m_abort;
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
