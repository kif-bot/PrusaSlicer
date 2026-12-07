#include "Slic3r/App/Lua/ConfigValueToLua.hpp"

#include "Slic3r/Domain/TemplateUtils.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace Slic3r::App::Lua {

sol::object to_lua(sol::state_view lua, const Domain::ConfigValue& value)
{
    return value.visit(
        Domain::overloaded{
            [&](const auto& scalar) -> sol::object { return sol::make_object(lua, scalar); },
            [&](std::optional<int> v) -> sol::object
            { return v ? sol::make_object(lua, *v) : sol::make_object(lua, sol::lua_nil); },
            [&](const Domain::Percentage& v) -> sol::object
            { return sol::make_object(lua, v.value); },
            [&](const Domain::FloatOrPercentage& v) -> sol::object
            { return sol::make_object(lua, v.float_value()); },
            [&](const Domain::Vec2d& v) -> sol::object
            { return lua.create_table_with("x", v.x(), "y", v.y()); },
            [&](const Domain::EnumWrapper& v) -> sol::object
            { return sol::make_object(lua, std::string{v.get_string()}); },
            [&](const Domain::EnumVectorWrapper& v) -> sol::object
            {
                const std::vector<std::string_view> names{v.get_strings()};
                return sol::make_object(
                    lua,
                    sol::as_table(std::vector<std::string>(names.begin(), names.end()))
                );
            },
            [&]<typename T>(const std::vector<T>& values) -> sol::object
            {
                sol::table table{lua.create_table()};
                for (size_t i = 0; i < values.size(); ++i) {
                    table[i + 1] = to_lua(lua, Domain::ConfigValue{T{values[i]}});
                }
                return table;
            },
        }
    );
}

} // namespace Slic3r::App::Lua
