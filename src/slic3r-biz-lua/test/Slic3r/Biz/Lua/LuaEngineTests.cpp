#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using Slic3r::Biz::Lua::AbortReason;
using Slic3r::Biz::Lua::LuaEngine;

namespace {

bool runs(LuaEngine& lua, const std::string& code)
{
    return lua.state().safe_script(code, sol::script_pass_on_error).valid();
}

} // namespace

// The engine of the project.plugin and print.print_mode plugin types must not change with the
// pipeline profile.
TEST_CASE("Default engine keeps the plugin sandbox", "[lua][sandbox]")
{
    LuaEngine lua;

    CHECK(runs(lua, "assert(string and table and math)"));
    CHECK(runs(lua, "assert(dofile == nil and loadfile == nil and load == nil)"));
    CHECK(runs(lua, "assert(os == nil and io == nil and package == nil and debug == nil)"));
    CHECK(runs(lua, "assert(coroutine == nil and require == nil)"));
    CHECK_FALSE(runs(lua, "setmetatable('text', {})"));
    CHECK_FALSE(runs(lua, "getmetatable('text')"));
    CHECK(runs(lua, "assert(getmetatable(setmetatable({}, {__index = {a = 1}})).__index.a == 1)"));
}

TEST_CASE("Default engine keeps the functions the pipeline profile restricts", "[lua][sandbox]")
{
    LuaEngine lua;

    CHECK(runs(lua, "assert(type(string.dump) == 'function')"));
    CHECK(runs(lua, "collectgarbage('collect'); collectgarbage()"));
    CHECK(runs(lua, "math.randomseed(); assert(math.random(1, 10))"));
    CHECK(runs(lua, "setmetatable({}, {__gc = function() end})"));
    CHECK(runs(lua, "assert(string.rep('ab', 3, ',') == 'ab,ab,ab')"));
    CHECK(runs(lua, "assert(json == nil and base64 == nil)"));
    CHECK(runs(lua, "assert(type(print) == 'function')"));
}

TEST_CASE("Default engine is never aborted", "[lua][sandbox]")
{
    LuaEngine lua;

    CHECK(runs(lua, "local n = 0 for i = 1, 100000 do n = n + i end"));
    CHECK(lua.abort_reason() == AbortReason::None);
    CHECK_NOTHROW(lua.throw_if_aborted());
}
