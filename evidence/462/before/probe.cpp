// Probe of the Lua engine on the base commit: only the existing API (default engine).
#include "Slic3r/Biz/Lua/LuaEngine.hpp"

#include <cstdio>
#include <cstring>
#include <string>

using Slic3r::Biz::Lua::LuaEngine;

static std::string eval(LuaEngine& lua, const char* code)
{
    sol::protected_function_result r = lua.state().safe_script(code, sol::script_pass_on_error);
    if (!r.valid()) {
        sol::error e = r;
        return std::string("error: ") + e.what();
    }
    return r.get_type() == sol::type::string ? r.get<std::string>() : std::string("(ok)");
}

int main(int argc, char** argv)
{
    if (argc > 1 && std::strcmp(argv[1], "loop") == 0) {
        LuaEngine lua;
        std::puts("running: while true do pcall(function() while true do end end) end");
        std::fflush(stdout);
        eval(lua, "while true do pcall(function() while true do end end) end");
        return 0;
    }
    const char* order = "local t = {} for i = 1, 500 do t['key' .. i] = i end "
                        "local keys = {} for k in pairs(t) do keys[#keys + 1] = k end "
                        "return table.concat(keys, ',', 1, 6)";
    // Three states alive at the same time (a destroyed state's address is often reused).
    LuaEngine states[3];
    for (int i = 0; i < 3; ++i) {
        std::printf("state %d: first keys of pairs(): %s\n", i, eval(states[i], order).c_str());
    }
    for (int i = 0; i < 3; ++i) {
        std::printf("state %d: math.random(1, 1000000) = %s\n", i,
            eval(states[i], "return tostring(math.random(1, 1000000))").c_str());
    }
    LuaEngine lua;
    std::printf("type(string.dump): %s\n", eval(lua, "return type(string.dump)").c_str());
    std::printf("collectgarbage('collect'): %s\n", eval(lua, "collectgarbage('collect') return 'allowed'").c_str());
    std::printf("math.randomseed(): %s\n", eval(lua, "math.randomseed() return 'allowed'").c_str());
    std::printf("setmetatable({}, {__gc = ...}): %s\n", eval(lua, "setmetatable({}, {__gc = function() end}) return 'allowed'").c_str());
    std::printf("json, base64: %s\n", eval(lua, "return tostring(json) .. ', ' .. tostring(base64)").c_str());
    return 0;
}
