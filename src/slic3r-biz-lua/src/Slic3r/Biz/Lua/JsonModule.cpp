#include "Sandbox.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <string>

#include <nlohmann/json.hpp>

// The `json` module of the pipeline profile.
//
// json.encode(value) -> string
// nil and json.null encode as null, booleans, numbers (integers stay integers; NaN and
// infinities are rejected), strings (must be valid UTF-8) and tables. A non-empty table whose
// keys are exactly 1..n encodes as an array; a table with string keys only (or an empty table)
// encodes as an object with keys sorted bytewise, so the output does not depend on the table
// iteration order. Other tables (mixed keys, holes, other key types), functions and userdata
// are rejected. Tables are read raw (metamethods are ignored). Nesting is limited to 128
// levels, which also rejects cycles.
// json.decode(string) -> value
// Strict RFC 8259 JSON (no comments, UTF-8). Objects and arrays become tables, null becomes
// json.null. Integers that do not fit a Lua integer become floats. The input is limited to
// 16 MiB and the nesting to 128 levels.
//
// Lua is built as C, so errors are raised with longjmp: every C++ object is destroyed before a
// call that can raise, and results are pushed from a function run under lua_pcall.

namespace Slic3r::Biz::Lua {

namespace {

using Json = nlohmann::json;

constexpr int max_depth = 128;
/// Values pushed between two checks of cancellation and deadline.
constexpr std::uint64_t poll_period = 0x10000;

/// Trivially destructible error text, safe to keep while Lua may raise.
struct ErrorText
{
    char text[256]{};
    bool set{false};

    template <class... Args>
    void format(const char* fmt, Args... args)
    {
        if constexpr (sizeof...(Args) == 0) {
            std::snprintf(text, sizeof(text), "%s", fmt);
        } else {
            std::snprintf(text, sizeof(text), fmt, args...);
        }
        set = true;
    }
};

bool encode_value(lua_State* L, int index, int depth, Json& out, ErrorText& error);

// On failure the traversal stops without restoring the stack: the caller raises an error.
bool encode_table(lua_State* L, int index, int depth, Json& out, ErrorText& error)
{
    if (depth >= max_depth) {
        error.format("nesting deeper than %d levels (or a cycle)", max_depth);
        return false;
    }
    lua_Integer integer_keys    = 0;
    lua_Integer max_integer_key = 0;
    lua_Integer string_keys     = 0;
    lua_pushnil(L);
    while (lua_next(L, index) != 0) {
        lua_pop(L, 1);
        if (lua_type(L, -1) == LUA_TSTRING) {
            ++string_keys;
        } else if (lua_isinteger(L, -1) && lua_tointeger(L, -1) > 0) {
            ++integer_keys;
            max_integer_key = std::max(max_integer_key, lua_tointeger(L, -1));
        } else {
            error.format(
                "table keys must be strings or positive integers, got %s",
                luaL_typename(L, -1)
            );
            return false;
        }
    }
    if (integer_keys > 0 && string_keys > 0) {
        error.format("a table mixes array and object keys");
        return false;
    }
    if (integer_keys > 0) {
        if (max_integer_key != integer_keys) {
            error.format("an array has holes");
            return false;
        }
        out = Json::array();
        for (lua_Integer i = 1; i <= integer_keys; ++i) {
            lua_rawgeti(L, index, i);
            if (!encode_value(L, lua_gettop(L), depth + 1, out.emplace_back(), error)) {
                return false;
            }
            lua_pop(L, 1);
        }
        return true;
    }
    out = Json::object();
    lua_pushnil(L);
    while (lua_next(L, index) != 0) {
        std::size_t size = 0;
        const char* key  = lua_tolstring(L, -2, &size);
        if (!encode_value(L, lua_gettop(L), depth + 1, out[std::string{key, size}], error)) {
            return false;
        }
        lua_pop(L, 1);
    }
    return true;
}

bool encode_value(lua_State* L, int index, int depth, Json& out, ErrorText& error)
{
    switch (lua_type(L, index)) {
    case LUA_TNIL:
        out = nullptr;
        return true;
    case LUA_TBOOLEAN:
        out = lua_toboolean(L, index) != 0;
        return true;
    case LUA_TNUMBER:
        if (lua_isinteger(L, index)) {
            out = static_cast<std::int64_t>(lua_tointeger(L, index));
        } else {
            const double value = lua_tonumber(L, index);
            if (!std::isfinite(value)) {
                error.format("cannot encode NaN or infinity");
                return false;
            }
            out = value;
        }
        return true;
    case LUA_TSTRING: {
        std::size_t size = 0;
        const char* text = lua_tolstring(L, index, &size);
        out              = std::string{text, size};
        return true;
    }
    case LUA_TLIGHTUSERDATA:
        if (lua_touserdata(L, index) == nullptr) {
            out = nullptr;
            return true;
        }
        break;
    case LUA_TTABLE:
        return encode_table(L, index, depth, out, error);
    default:
        break;
    }
    error.format("cannot encode a value of type %s", luaL_typename(L, index));
    return false;
}

int push_string(lua_State* L)
{
    const auto& text = *static_cast<const std::string*>(lua_touserdata(L, 1));
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int encode(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    luaL_checkany(L, 1);
    lua_settop(L, 1);
    // Room for the traversal (key, value and array item per level) and for the result call.
    luaL_checkstack(L, 3 * max_depth + 8, "json.encode");

    ErrorText error;
    std::uint64_t result_size = 0;
    int status                = LUA_OK;
    {
        try {
            Json document;
            if (encode_value(L, 1, 0, document, error)) {
                std::string text = document.dump(-1, ' ', false, Json::error_handler_t::strict);
                result_size      = text.size();
                const std::uint64_t limit = Sandbox::of(L).options().output_limit;
                if (limit == 0 || result_size <= limit) {
                    lua_pushcfunction(L, push_string);
                    lua_pushlightuserdata(L, &text);
                    status = lua_pcall(L, 1, 1, 0);
                }
            }
        } catch (const Json::type_error&) {
            error.format("a string is not valid UTF-8");
        } catch (const std::exception& e) {
            error.format("%s", e.what());
        }
    }
    if (error.set) {
        return luaL_error(L, "json.encode: %s", error.text);
    }
    if (status != LUA_OK) {
        return lua_error(L);
    }
    Sandbox::check_output_size(L, result_size, "json.encode");
    return 1;
}

struct DecodeState
{
    std::uint64_t pushed{0};
};

void push_value(lua_State* L, const Json& value, int depth, DecodeState& state)
{
    if (++state.pushed % poll_period == 0) {
        Sandbox::poll_or_raise(L);
    }
    switch (value.type()) {
    case Json::value_t::null:
        lua_pushlightuserdata(L, nullptr);
        return;
    case Json::value_t::boolean:
        lua_pushboolean(L, *value.get_ptr<const Json::boolean_t*>());
        return;
    case Json::value_t::number_integer:
        lua_pushinteger(
            L,
            static_cast<lua_Integer>(*value.get_ptr<const Json::number_integer_t*>())
        );
        return;
    case Json::value_t::number_unsigned: {
        const Json::number_unsigned_t number = *value.get_ptr<const Json::number_unsigned_t*>();
        if (number <= static_cast<Json::number_unsigned_t>(LUA_MAXINTEGER)) {
            lua_pushinteger(L, static_cast<lua_Integer>(number));
        } else {
            lua_pushnumber(L, static_cast<lua_Number>(number));
        }
        return;
    }
    case Json::value_t::number_float:
        lua_pushnumber(L, static_cast<lua_Number>(*value.get_ptr<const Json::number_float_t*>()));
        return;
    case Json::value_t::string: {
        const Json::string_t& text = *value.get_ptr<const Json::string_t*>();
        lua_pushlstring(L, text.data(), text.size());
        return;
    }
    case Json::value_t::array: {
        if (depth >= max_depth) {
            luaL_error(L, "json.decode: nesting deeper than %d levels", max_depth);
        }
        const Json::array_t& array = *value.get_ptr<const Json::array_t*>();
        lua_createtable(L, static_cast<int>(array.size()), 0);
        lua_Integer index = 0;
        for (const Json& item : array) {
            push_value(L, item, depth + 1, state);
            lua_rawseti(L, -2, ++index);
        }
        return;
    }
    case Json::value_t::object: {
        if (depth >= max_depth) {
            luaL_error(L, "json.decode: nesting deeper than %d levels", max_depth);
        }
        const Json::object_t& object = *value.get_ptr<const Json::object_t*>();
        lua_createtable(L, 0, static_cast<int>(object.size()));
        for (const auto& item : object) {
            lua_pushlstring(L, item.first.data(), item.first.size());
            push_value(L, item.second, depth + 1, state);
            lua_rawset(L, -3);
        }
        return;
    }
    case Json::value_t::binary:
    case Json::value_t::discarded:
        break;
    }
    luaL_error(L, "json.decode: unsupported value");
}

int push_document(lua_State* L)
{
    const auto& document = *static_cast<const Json*>(lua_touserdata(L, 1));
    DecodeState state;
    push_value(L, document, 0, state);
    return 1;
}

int decode(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size = 0;
    const char* text = luaL_checklstring(L, 1, &size);
    if (size > max_subject_size) {
        return luaL_error(
            L,
            "json.decode: input of %I bytes exceeds the limit of %I bytes",
            static_cast<LUAI_UACINT>(size),
            static_cast<LUAI_UACINT>(max_subject_size)
        );
    }
    // Room for the tables and keys on the path to the deepest value and for the result call.
    luaL_checkstack(L, 2 * max_depth + 8, "json.decode");

    ErrorText error;
    int status = LUA_OK;
    {
        try {
            Json document = Json::parse(text, text + size);
            lua_pushcfunction(L, push_document);
            lua_pushlightuserdata(L, &document);
            status = lua_pcall(L, 1, 1, 0);
        } catch (const std::exception& e) {
            error.format("%s", e.what());
        }
    }
    if (error.set) {
        return luaL_error(L, "json.decode: %s", error.text);
    }
    if (status != LUA_OK) {
        return lua_error(L);
    }
    return 1;
}

} // namespace

void open_json(lua_State* L)
{
    lua_createtable(L, 0, 3);
    lua_pushcfunction(L, encode);
    lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, decode);
    lua_setfield(L, -2, "decode");
    lua_pushlightuserdata(L, nullptr);
    lua_setfield(L, -2, "null");
    lua_setglobal(L, "json");
}

} // namespace Slic3r::Biz::Lua
