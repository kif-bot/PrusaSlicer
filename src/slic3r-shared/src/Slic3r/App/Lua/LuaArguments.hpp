#pragma once

#include "Slic3r/Biz/Lua/LuaException.hpp"

#include <fmt/format.h>
#include <sol/sol.hpp>

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace Slic3r::App::Lua {

// Checks of the arguments of the host functions of the post-processor API. They run in native
// code and throw Biz::Lua::LuaException (the guard turns it into a Lua error). Values are never
// converted: a number given as a string is an error.

inline bool is_nil(const sol::object& object)
{
    return !object.valid()
        || object.get_type() == sol::type::lua_nil
        || object.get_type() == sol::type::none;
}

inline std::string string_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::string) {
        throw Biz::Lua::LuaException{fmt::format("{} must be a string", what)};
    }
    return object.as<std::string>();
}

/**
 * @brief A string argument without a copy: the view is valid while the object holds the string.
 */
inline std::string_view string_view_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::string) {
        throw Biz::Lua::LuaException{fmt::format("{} must be a string", what)};
    }
    return object.as<std::string_view>();
}

inline double number_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::number) {
        throw Biz::Lua::LuaException{fmt::format("{} must be a number", what)};
    }
    return object.as<double>();
}

inline int64_t integer_arg(const sol::object& object, const std::string_view what)
{
    const double value{number_arg(object, what)};
    if (std::floor(value) != value || std::abs(value) > 9.0e15) {
        throw Biz::Lua::LuaException{fmt::format("{} must be an integer", what)};
    }
    return static_cast<int64_t>(value);
}

inline sol::table table_arg(const sol::object& object, const std::string_view what)
{
    if (object.get_type() != sol::type::table) {
        throw Biz::Lua::LuaException{fmt::format("{} must be a table", what)};
    }
    return object.as<sol::table>();
}

/**
 * @brief The length of a table without its __len metamethod (lua_rawlen).
 */
inline size_t raw_length(const sol::table& table)
{
    lua_State* L{table.lua_state()};
    if (lua_checkstack(L, 1) == 0) {
        throw Biz::Lua::LuaException{"The Lua stack is full"};
    }
    table.push(L);
    const size_t length{static_cast<size_t>(lua_rawlen(L, -1))};
    lua_pop(L, 1);
    return length;
}

} // namespace Slic3r::App::Lua
