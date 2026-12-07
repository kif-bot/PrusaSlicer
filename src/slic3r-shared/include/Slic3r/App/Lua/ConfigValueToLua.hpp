#pragma once

#include "Slic3r/Domain/ConfigValue.hpp"

#include <sol/sol.hpp>

namespace Slic3r::App::Lua {

/**
 * @brief A config value as a Lua value: scalars as numbers, booleans and strings, a nil optional as
 * nil, percentages as their number, points as {x, y}, enums as their serialized names and vectors
 * as arrays (1-based).
 */
sol::object to_lua(sol::state_view lua, const Domain::ConfigValue& value);

} // namespace Slic3r::App::Lua
