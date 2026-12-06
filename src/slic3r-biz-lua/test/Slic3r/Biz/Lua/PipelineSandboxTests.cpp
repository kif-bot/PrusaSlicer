#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using Catch::Generators::as;
using Catch::Matchers::ContainsSubstring;
using Slic3r::Biz::Lua::AbortReason;
using Slic3r::Biz::Lua::LuaEngine;
using Slic3r::Biz::Lua::LuaException;

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::size_t MiB = 1024 * 1024;

struct RunResult
{
    bool ok;
    std::string text;
};

RunResult run(LuaEngine& lua, const std::string& code)
{
    sol::protected_function_result result =
        lua.state().safe_script(code, sol::script_pass_on_error);
    if (!result.valid()) {
        const sol::error error = result;
        return {false, error.what()};
    }
    if (result.return_count() > 0 && result.get_type() == sol::type::string) {
        return {true, result.get<std::string>()};
    }
    return {true, {}};
}

LuaEngine::PipelineOptions with_deadline(Clock::duration timeout)
{
    LuaEngine::PipelineOptions options;
    options.deadline = Clock::now() + timeout;
    return options;
}

/// Runs code that never ends by itself and checks that the deadline stops it.
void check_stopped_by_deadline(const std::string& code)
{
    CAPTURE(code);
    LuaEngine lua{with_deadline(100ms)};
    const auto start       = Clock::now();
    const RunResult result = run(lua, code);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("exceeded its time limit"));
    CHECK(lua.abort_reason() == AbortReason::Timeout);
    CHECK(Clock::now() - start < 20s);
}

} // namespace

TEST_CASE("Pipeline profile exposes only the sandboxed libraries", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    const std::string absent = GENERATE(
        as<std::string>{},
        "os",
        "io",
        "load",
        "loadfile",
        "dofile",
        "package",
        "require",
        "debug",
        "coroutine",
        "utf8",
        "string.dump"
    );
    CAPTURE(absent);
    CHECK(run(lua, "assert(" + absent + " == nil)").ok);
}

TEST_CASE("Pipeline profile restricts collectgarbage to count", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(run(lua, "assert(type(collectgarbage('count')) == 'number')").ok);
    for (const std::string option : {"", "'collect'", "'step'", "'stop'", "'incremental'", "nil"}) {
        CAPTURE(option);
        const RunResult result = run(lua, "collectgarbage(" + option + ")");
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.text, ContainsSubstring("only the \"count\" option"));
    }
}

TEST_CASE("Pipeline profile rejects finalizers", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    // A finalizer runs with hooks disabled: an endless one could not be stopped.
    for (const std::string gc : {"function() while true do end end", "false", "{}"}) {
        CAPTURE(gc);
        const RunResult result = run(lua, "setmetatable({}, {__gc = " + gc + "})");
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.text, ContainsSubstring("__gc"));
    }
    CHECK(run(lua, "local t = setmetatable({}, {__index = {a = 1}}) assert(t.a == 1)").ok);
    CHECK(run(lua, "assert(setmetatable({}, nil))").ok);
    CHECK_FALSE(run(lua, "setmetatable('text', {})").ok);
}

TEST_CASE("Pipeline profile sends print to the log callback", "[lua][sandbox]")
{
    std::vector<std::string> lines;
    LuaEngine::PipelineOptions options;
    options.log = [&lines](std::string_view line) { lines.emplace_back(line); };
    LuaEngine lua{std::move(options)};

    REQUIRE(
        run(
            lua,
            "print('a', 1, 2.5, nil, true) print() print(setmetatable({}, {__tostring = function() return 'T' end}))"
        )
            .ok
    );
    REQUIRE(lines.size() == 3);
    CHECK(lines[0] == "a\t1\t2.5\tnil\ttrue");
    CHECK(lines[1].empty());
    CHECK(lines[2] == "T");

    LuaEngine silent{LuaEngine::PipelineOptions{}};
    CHECK(run(silent, "print('nobody listens')").ok);
}

TEST_CASE("Memory limit stops allocation bombs", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.memory_limit = 32 * MiB;
    LuaEngine lua{std::move(options)};

    const std::string bomb = GENERATE(
        as<std::string>{},
        "local s = string.rep('x', 64 * 1024 * 1024)",
        "local s = 'x' for i = 1, 40 do s = s .. s end",
        "local t = {} for i = 1, 1e9 do t[i] = i end",
        "local t = {} for i = 1, 1e9 do t[#t + 1] = {} end",
        "local t = {} for i = 1, 20 do t[i] = string.rep(tostring(i % 10), 1024 * 1024) end "
        "local s = table.concat(t)",
        "local s = string.rep('ab', 4 * 1024 * 1024) local r = s:gsub('a', 'xyz12345')"
    );
    CAPTURE(bomb);
    const RunResult result = run(lua, bomb);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("not enough memory"));

    // The heap stays usable once the bomb is collected.
    CHECK(run(lua, "local t = {} for i = 1, 1000 do t[i] = tostring(i) end").ok);
}

TEST_CASE("Memory limit error can be caught like any Lua error", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.memory_limit = 16 * MiB;
    LuaEngine lua{std::move(options)};

    const RunResult result = run(lua, R"(
        local ok, err = pcall(function() local t = {} for i = 1, 1e9 do t[i] = i end end)
        assert(not ok)
        return tostring(err)
    )");
    CHECK(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("not enough memory"));
    CHECK(lua.abort_reason() == AbortReason::None);
}

TEST_CASE("Unlimited memory is the default", "[lua][sandbox][limits]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(
        run(lua, "local s = string.rep('x', 64 * 1024 * 1024) assert(#s == 64 * 1024 * 1024)").ok
    );
}

TEST_CASE("Deadline stops endless Lua code", "[lua][sandbox][limits]")
{
    check_stopped_by_deadline("while true do end");
    check_stopped_by_deadline("local function f() return f() end f()");
    check_stopped_by_deadline("local t = {} while true do t[1] = (t[1] or 0) + 1 end");
}

TEST_CASE("Abort cannot be swallowed by pcall or xpcall", "[lua][sandbox][limits]")
{
    check_stopped_by_deadline("while true do pcall(function() while true do end end) end");
    check_stopped_by_deadline("pcall(function() while true do end end) return 'survived'");
    check_stopped_by_deadline("while true do pcall(error, 'x') end");
    check_stopped_by_deadline(
        "while true do xpcall(function() while true do end end, function(m) return m end) end"
    );
    check_stopped_by_deadline(
        "xpcall(function() while true do end end, function() while true do end end) "
        "return 'survived'"
    );
    check_stopped_by_deadline(
        "while true do local ok = pcall(pcall, function() while true do end end) end"
    );
    check_stopped_by_deadline(
        "local t = setmetatable({}, {__index = function() while true do end end}) "
        "while true do pcall(function() return t.x end) end"
    );
}

TEST_CASE("xpcall keeps its semantics", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(
        run(lua, R"(
        local ok, msg = xpcall(error, function(m) return 'handled: ' .. m end, 'x', 0)
        assert(not ok and msg == 'handled: x')
        local ok2, a, b = xpcall(function(p, q) return p + q, p * q end, print, 2, 3)
        assert(ok2 and a == 5 and b == 6)
        local ok3, msg3 = xpcall(error, function(m) error('again') end, 'x')
        assert(not ok3)
        assert(not pcall(xpcall, error))
        return 'ok'
    )")
            .text
        == "ok"
    );
}

TEST_CASE("Deadline stops the table functions on huge lengths", "[lua][sandbox][limits]")
{
    // These loops run in C without hooks; the length operator or the range is not bounded by
    // the size of the table.
    check_stopped_by_deadline("table.move({}, 1, math.maxinteger - 1, 2)");
    check_stopped_by_deadline("pcall(table.move, {}, 1, 1 << 40, 3, {}) return 'survived'");
    check_stopped_by_deadline(
        "local t = setmetatable({}, {__len = function() return 1 << 40 end}) table.insert(t, 1, 'x')"
    );
    check_stopped_by_deadline(
        "local t = setmetatable({}, {__len = function() return 1 << 40 end}) table.remove(t, 1)"
    );
}

TEST_CASE("Table functions keep their semantics", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(run(lua, R"(
        local t = {1, 2, 3}
        table.insert(t, 4)
        table.insert(t, 1, 0)
        assert(table.concat(t, ',') == '0,1,2,3,4')
        assert(table.remove(t) == 4)
        assert(table.remove(t, 1) == 0)
        assert(table.concat(t, ',') == '1,2,3')
        assert(table.remove({}) == nil)
        table.move(t, 1, 3, 2)
        assert(table.concat(t, ',') == '1,1,2,3')
        table.move(t, 2, 4, 1)
        assert(table.concat(t, ',') == '1,2,3,3')
        local d = table.move({7, 8}, 1, 2, 3, {1, 2})
        assert(table.concat(d, ',') == '1,2,7,8')
        assert(not pcall(table.insert, t, 10, 'x'))
        assert(not pcall(table.insert, t))
        assert(not pcall(table.remove, t, 10))
        assert(not pcall(table.move, {}, -1, math.maxinteger, 1))
        assert(not pcall(table.insert, 'text', 'x'))
    )")
              .ok);
}

TEST_CASE("Cancellation from another thread stops the run", "[lua][sandbox][limits]")
{
    std::atomic<bool> cancel{false};
    LuaEngine::PipelineOptions options;
    options.cancel_requested = [&cancel] { return cancel.load(); };
    LuaEngine lua{std::move(options)};

    std::thread canceller{
        [&cancel]
        {
            std::this_thread::sleep_for(50ms);
            cancel = true;
        }
    };
    const RunResult result = run(lua, "while true do pcall(function() while true do end end) end");
    canceller.join();

    CHECK_FALSE(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("was cancelled"));
    CHECK(lua.abort_reason() == AbortReason::Cancelled);
}

TEST_CASE("A throwing cancel callback cancels the run", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.cancel_requested = []() -> bool { throw std::runtime_error("broken"); };
    LuaEngine lua{std::move(options)};

    CHECK_FALSE(run(lua, "while true do end").ok);
    CHECK(lua.abort_reason() == AbortReason::Cancelled);
}

TEST_CASE("Abort is sticky", "[lua][sandbox][limits]")
{
    bool cancel = false;
    LuaEngine::PipelineOptions options;
    options.cancel_requested = [&cancel] { return cancel; };
    LuaEngine lua{std::move(options)};
    lua.state().set_function(
        "host",
        [&lua]
        {
            lua.throw_if_aborted();
            return 1;
        }
    );

    REQUIRE(run(lua, "assert(host() == 1)").ok);
    cancel = true;

    SECTION("host functions raise")
    {
        const RunResult result = run(lua, "local ok, err = pcall(host) return tostring(ok)");
        CHECK_FALSE(result.ok);
        CHECK(lua.abort_reason() == AbortReason::Cancelled);
        CHECK_THROWS_AS(lua.throw_if_aborted(), LuaException);
    }
    SECTION("every following instruction raises")
    {
        CHECK_FALSE(run(lua, "while true do end").ok);
        cancel = false;
        CHECK(lua.abort_reason() == AbortReason::Cancelled);
        CHECK_FALSE(run(lua, "return 1").ok);
        CHECK_FALSE(run(lua, "local x = 1").ok);
        CHECK_THROWS_AS(lua.throw_if_aborted(), LuaException);
    }
    SECTION("the provided functions raise")
    {
        CHECK_FALSE(run(lua, "while true do end").ok);
        sol::protected_function encode              = lua.state()["json"]["encode"];
        const sol::protected_function_result result = encode(1);
        CHECK_FALSE(result.valid());
        sol::protected_function insert = lua.state()["table"]["insert"];
        CHECK_FALSE(insert(lua.state().create_table(), 1).valid());
    }
}

TEST_CASE("Pattern functions reject large subjects", "[lua][sandbox][limits]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};
    REQUIRE(run(lua, "big = string.rep('a', 16 * 1024 * 1024 + 1) limit = big:sub(2)").ok);

    const std::string call = GENERATE(
        as<std::string>{},
        "string.find(big, 'b')",
        "big:find('b', 1, true)",
        "string.match(big, 'b')",
        "string.gmatch(big, 'b')",
        "string.gsub(big, 'b', 'c')",
        "big:gsub('b', 'c')"
    );
    CAPTURE(call);
    const RunResult result = run(lua, "return " + call);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("exceeds the limit"));

    std::string at_limit = call;
    at_limit.replace(at_limit.find("big"), 3, "limit");
    CHECK(run(lua, "return " + at_limit).ok);
}

TEST_CASE("String results are limited by the output limit", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.output_limit = MiB;
    LuaEngine lua{std::move(options)};

    for (const std::string code :
         {"string.rep('ab', 1024 * 1024)",
          "string.rep('a', 1024 * 1024, ',')",
          "string.rep('a', math.maxinteger, 'b')",
          "string.rep('', math.maxinteger, 'b')",
          "string.rep('a', 1000):gsub('a', string.rep('b', 2000))",
          "string.rep('a', 1024):gsub('', string.rep('b', 1024))"})
    {
        CAPTURE(code);
        const RunResult result = run(lua, "local s = " + code);
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.text, ContainsSubstring("exceeds the output limit"));
    }
    CHECK(run(lua, "assert(#string.rep('a', 1024 * 1024) == 1024 * 1024)").ok);
    CHECK(run(lua, "assert(string.rep('ab', 3, ',') == 'ab,ab,ab')").ok);
    CHECK(run(lua, "assert(string.rep('ab', 0) == '' and string.rep('', 1e9) == '')").ok);
    CHECK(run(lua, "assert(select(2, string.rep('a', 10):gsub('a', 'bb')) == 10)").ok);
    CHECK(
        run(lua, "local n = 0 for w in ('a b c'):gmatch('%a') do n = n + 1 end assert(n == 3)").ok
    );
}

TEST_CASE("math.random is seeded by the host", "[lua][sandbox][determinism]")
{
    const std::string sequence =
        "local t = {} for i = 1, 20 do t[#t + 1] = math.random(1, 1000000) end "
        "t[#t + 1] = string.format('%.17g', math.random()) return table.concat(t, ',')";
    const auto run_with_seed = [&sequence](std::uint64_t seed)
    {
        LuaEngine::PipelineOptions options;
        options.random_seed = seed;
        LuaEngine lua{std::move(options)};
        return run(lua, sequence).text;
    };

    CHECK(run_with_seed(42) == run_with_seed(42));
    CHECK(run_with_seed(0xffffffffffffffffull) == run_with_seed(0xffffffffffffffffull));
    CHECK(run_with_seed(42) != run_with_seed(43));

    LuaEngine lua{LuaEngine::PipelineOptions{}};
    const RunResult no_seed = run(lua, "math.randomseed()");
    CHECK_FALSE(no_seed.ok);
    CHECK_THAT(no_seed.text, ContainsSubstring("needs a seed"));
    CHECK(
        run(
            lua,
            "math.randomseed(7) local a = math.random() math.randomseed(7) assert(a == math.random())"
        )
            .ok
    );
}

TEST_CASE(
    "Iteration order of string keys is the same in every state",
    "[lua][sandbox][determinism]"
)
{
    const std::string order =
        "local t = {} for i = 1, 500 do t['key' .. i] = i end "
        "t.layer = 1 t.z = 2 t.role = 3 t['a much longer string key over forty characters'] = 4 "
        "local keys = {} for k in pairs(t) do keys[#keys + 1] = k end "
        "return table.concat(keys, ',')";

    // The engines live at the same time: with a randomized hash seed (derived from the address of
    // the state and the time) their orders would differ.
    std::vector<std::unique_ptr<LuaEngine>> engines;
    for (int i = 0; i < 4; ++i) {
        LuaEngine::PipelineOptions options;
        options.random_seed = static_cast<std::uint64_t>(i);
        engines.push_back(std::make_unique<LuaEngine>(std::move(options)));
        engines.push_back(std::make_unique<LuaEngine>());
    }
    std::vector<std::string> orders;
    for (const auto& engine : engines) {
        orders.push_back(run(*engine, order).text);
    }
    REQUIRE_FALSE(orders.front().empty());
    for (const std::string& other : orders) {
        CHECK(other == orders.front());
    }
}
