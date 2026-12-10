#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Biz/Lua/LuaException.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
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
    CHECK_THAT(
        result.text,
        ContainsSubstring("not enough memory") || ContainsSubstring("exceeded its memory limit")
    );
    CHECK(lua.abort_reason() == AbortReason::MemoryLimit);

    // The abort is sticky: the engine runs nothing more.
    const RunResult after = run(lua, "return 'continued'");
    CHECK_FALSE(after.ok);
    CHECK_THAT(after.text, ContainsSubstring("exceeded its memory limit"));
    CHECK_THROWS_WITH(lua.run_script("return 1"), ContainsSubstring("exceeded its memory limit"));
}

TEST_CASE("Memory limit abort cannot be caught by pcall or xpcall", "[lua][sandbox][limits]")
{
    // Bombs in Lua code and inside C functions (where hooks do not run).
    const std::string bomb = GENERATE(
        as<std::string>{},
        "function() local t = {} for i = 1, 1e9 do t[i] = i end end",
        "function() local s = 'x' for i = 1, 40 do s = s .. s end end",
        "string.rep, 'x', 64 * 1024 * 1024",
        "table.concat, (function() local s = string.rep('x', 1024 * 1024) local t = {} "
        "for i = 1, 64 do t[i] = s end return t end)()",
        "json.encode, (function() local s = string.rep('a', 65536) local t = {} "
        "for i = 1, 300 do t[i] = s end return t end)()"
    );
    CAPTURE(bomb);
    const std::string code = GENERATE(
        as<std::string>{},
        "local ok, err = pcall(BOMB) return 'continued'",
        "local ok, err = xpcall(function() return pcall(BOMB) end, function(m) return m end) "
        "return 'continued'",
        "for i = 1, 100 do pcall(BOMB) end return 'continued'",
        "while true do pcall(BOMB) end",
        "return pcall(BOMB)"
    );
    std::string script = code;
    script.replace(script.find("BOMB"), 4, bomb);
    CAPTURE(script);

    LuaEngine::PipelineOptions options;
    options.memory_limit = 16 * MiB;
    options.deadline     = Clock::now() + 60s; // only a safety net: the memory limit must win
    LuaEngine lua{std::move(options)};
    const RunResult result = run(lua, script);
    if (code.rfind("return pcall", 0) != 0) {
        CHECK_FALSE(result.ok);
    } // else a tail call: the chunk returns without another instruction, and the host sees the
    // abort through abort_reason(), as for the deadline
    CHECK(lua.abort_reason() == AbortReason::MemoryLimit);

    // The same through the engine entry point: the host sees the memory limit.
    LuaEngine::PipelineOptions entry_options;
    entry_options.memory_limit = 16 * MiB;
    entry_options.deadline     = Clock::now() + 60s;
    LuaEngine entry{std::move(entry_options)};
    CHECK_THROWS_WITH(entry.run_script(script), ContainsSubstring("exceeded its memory limit"));
    CHECK(entry.abort_reason() == AbortReason::MemoryLimit);
}

TEST_CASE("Memory recovered by the emergency collection is not an abort", "[lua][sandbox][limits]")
{
    // Each iteration leaves a large garbage string behind; at the limit Lua collects it and
    // retries the allocation, which then succeeds.
    LuaEngine::PipelineOptions options;
    options.memory_limit = 16 * MiB;
    LuaEngine lua{std::move(options)};
    const RunResult result = run(lua, R"(
        for i = 1, 200 do
            local s = string.rep(tostring(i % 10), 6 * 1024 * 1024)
            assert(#s == 6 * 1024 * 1024)
        end
        return 'done'
    )");
    CHECK(result.ok);
    CHECK(result.text == "done");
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

TEST_CASE("Pattern captures are limited by the output limit", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.output_limit = MiB;
    LuaEngine lua{std::move(options)};
    // `..` is not limited by the output limit, so the subject can be larger than it.
    REQUIRE(run(lua, "local half = string.rep('a', 1024 * 1024) big = half .. half .. 'b'").ok);

    for (const std::string code :
         {"big:match('(a+)')",
          "big:match('a+')",
          "big:match('(a+)(b)')",
          "select(3, big:find('(a+)'))",
          "(function() for c in big:gmatch('(a+)') do end end)()",
          "(function() for c in big:gmatch('a+') do end end)()"})
    {
        CAPTURE(code);
        const RunResult result = run(lua, "local r = " + code);
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.text, ContainsSubstring("exceeds the output limit"));
    }
    CHECK(run(lua, R"(
        local first, last = big:find('a+')
        assert(first == 1 and last == 2 * 1024 * 1024)
        assert(big:match('(aa)b') == 'aa')
        assert(big:match('()b') == 2 * 1024 * 1024 + 1)
        local n = 0
        for a, p in big:gmatch('(a)()') do n = n + 1 if n == 3 then assert(p == 4) break end end
        assert(n == 3)
        local words = {}
        for w in ('one two'):gmatch('%a+') do words[#words + 1] = w end
        assert(words[1] == 'one' and words[2] == 'two' and #words == 2)
    )")
              .ok);
}

TEST_CASE("Native helpers poll cancellation inside long inputs", "[lua][sandbox][limits]")
{
    // The flag is set from Lua right before the helper is called, so the helper itself has to
    // notice it. Without polling, each case would finish (or run out of memory) instead.
    bool cancel = false;
    LuaEngine::PipelineOptions options;
    options.memory_limit     = 512 * MiB;
    options.cancel_requested = [&cancel] { return cancel; };
    LuaEngine lua{std::move(options)};
    lua.state().set_function("arm", [&cancel] { cancel = true; });

    const std::string code = GENERATE(
        as<std::string>{},
        // About 4 GiB of output from a small, shared structure.
        "local s = string.rep('x', 1024) local row = {} for i = 1, 1000 do row[i] = s end "
        "local t = {} for i = 1, 1000 do t[i] = row end arm() return json.encode(t)",
        "local t = {} for i = 1, 200000 do t['k' .. i] = i end arm() return json.encode(t)",
        "local text = '[' .. string.rep('1,', 4 * 1024 * 1024) .. '1]' arm() "
        "return json.decode(text)",
        "local text = '\"' .. string.rep('a', 16 * 1024 * 1024 - 2) .. '\"' arm() "
        "return json.decode(text)",
        "local s = string.rep('a', 16 * 1024 * 1024) arm() return base64.encode(s)",
        "local s = string.rep('YWJj', 4 * 1024 * 1024) arm() return base64.decode(s)",
        "local t = {} for i = 1, 200000 do t[i] = 'x' end arm() return table.concat(t)",
        "local t = {} for i = 1, 200000 do t[i] = -i end arm() table.sort(t)"
    );
    CAPTURE(code);
    const RunResult result = run(lua, code);
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("was cancelled"));
    CHECK(lua.abort_reason() == AbortReason::Cancelled);
}

TEST_CASE("Deadline stops table.sort and table.concat on huge lengths", "[lua][sandbox][limits]")
{
    // rawlen and rawequal are C functions: element access neither allocates nor runs Lua code.
    check_stopped_by_deadline(
        "local t = setmetatable({}, {__len = function() return (1 << 31) - 2 end, "
        "__index = rawlen, __newindex = rawequal}) table.sort(t)"
    );
    check_stopped_by_deadline(
        "local t = setmetatable({}, {__len = function() return 1 << 40 end, __index = rawlen}) "
        "table.concat(t)"
    );
}

TEST_CASE("table.sort and table.concat keep their semantics", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(run(lua, R"(
        local t = {5, 3, 9, 1, 7, 2, 8, 4, 6, 0}
        table.sort(t)
        assert(table.concat(t, ',') == '0,1,2,3,4,5,6,7,8,9')
        table.sort(t, function(a, b) return a > b end)
        assert(table.concat(t, ',') == '9,8,7,6,5,4,3,2,1,0')
        local words = {'pear', 'apple', 'fig'}
        table.sort(words)
        assert(table.concat(words, ' ') == 'apple fig pear')
        local big = {} for i = 1, 5000 do big[i] = (i * 7919) % 5003 end
        table.sort(big)
        for i = 2, #big do assert(big[i - 1] <= big[i]) end
        assert(not pcall(table.sort, {9, 8, 7, 6, 5, 4, 3, 2, 1, 0}, function() return true end))
        assert(not pcall(table.sort, {1, 'x'}))
        assert(not pcall(table.sort, {1, 2}, 'not a function'))
        table.sort({})
        assert(table.concat({1, 2, 3}, ', ', 2, 3) == '2, 3')
        assert(table.concat({}, ',') == '')
        assert(table.concat({'a'}, ',', 1, 0) == '')
        assert(not pcall(table.concat, {1, {}, 3}))
        assert(table.concat(setmetatable({}, {__len = function() return 2 end,
            __index = function(_, i) return 'v' .. i end})) == 'v1v2')
    )")
              .ok);
}

TEST_CASE(
    "table.sort orders equal elements the same way in every run",
    "[lua][sandbox][determinism]"
)
{
    // Groups of 8 equal keys in an order that unbalances the partitions, so ltablib.c chooses
    // pivots from clock() and time() (its l_randomizePivot) and stock Lua orders the equal
    // elements differently from run to run. The profile uses a fixed pivot sequence instead.
    const std::string code = R"(
        local n = 40000
        local t = {}
        for i = 1, n do t[i] = {key = ((i % 2 == 0) and i or n - i) // 8, id = i} end
        table.sort(t, function(a, b) return a.key < b.key end)
        local checksum = 0
        for i = 1, n do
            assert(i == 1 or t[i - 1].key <= t[i].key)
            checksum = (checksum * 31 + t[i].id) % 2147483647
        end
        return tostring(checksum)
    )";
    LuaEngine first{LuaEngine::PipelineOptions{}};
    LuaEngine second{LuaEngine::PipelineOptions{}};
    const RunResult a = run(first, code);
    REQUIRE(a.ok);
    CHECK(a.text == run(second, code).text);
    // The same order in every process and on every platform.
    CHECK(a.text == "394447881");
}

TEST_CASE("Pipeline profile formats values without addresses", "[lua][sandbox][determinism]")
{
    std::vector<std::string> lines;
    LuaEngine::PipelineOptions options;
    options.log = [&lines](std::string_view line) { lines.emplace_back(line); };
    LuaEngine lua{std::move(options)};

    CHECK(run(lua, R"(
        assert(tostring({}) == 'table')
        assert(tostring(print) == 'function')
        assert(tostring(function() end) == 'function')
        assert(tostring(json.null) == 'userdata')
        assert(tostring(setmetatable({}, {__name = 'Layer'})) == 'Layer')
        assert(tostring(setmetatable({}, {__tostring = function() return 'custom' end})) == 'custom')
        assert(tostring(1.5) == '1.5' and tostring(10) == '10' and tostring(nil) == 'nil')
        assert(string.format('%s|%s|%s', {}, print, 'x') == 'table|function|x')
        assert(string.format('%5s|%-6s|', 1, true) == '    1|true  |')
        assert(string.format('%d%%', 50) == '50%')
        assert(not pcall(tostring))
    )")
              .ok);
    const RunResult pointer = run(lua, "return string.format('%p', {})");
    CHECK_FALSE(pointer.ok);
    CHECK_THAT(pointer.text, ContainsSubstring("%p"));
    CHECK_FALSE(run(lua, "return string.format('%10p', print)").ok);
    REQUIRE(run(lua, "print({}, print)").ok);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0] == "table\tfunction");
}

TEST_CASE("Pipeline profile keeps the metatable rules", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(run(lua, R"(
        local mt = {}
        local t = setmetatable({}, mt)
        assert(getmetatable(t) == mt)
        assert(getmetatable({}) == nil)
        local locked = setmetatable({}, {__metatable = 'locked'})
        assert(getmetatable(locked) == 'locked')
        assert(not pcall(setmetatable, locked, {}))
        assert(not pcall(setmetatable, {}, 1))
        assert(not pcall(getmetatable, 'text'))
        assert(setmetatable(t, nil) == t and getmetatable(t) == nil)
    )")
              .ok);
    const RunResult result = run(lua, "getmetatable('text')");
    CHECK_FALSE(result.ok);
    CHECK_THAT(result.text, ContainsSubstring("Invalid metadata target"));
}

TEST_CASE("run_script polls cancellation and deadline at its boundaries", "[lua][sandbox][limits]")
{
    SECTION("a run cancelled before it starts does not run")
    {
        LuaEngine::PipelineOptions options;
        options.cancel_requested = [] { return true; };
        LuaEngine lua{std::move(options)};
        CHECK_THROWS_WITH(lua.run_script("ran = true"), ContainsSubstring("was cancelled"));
        CHECK(lua.abort_reason() == AbortReason::Cancelled);
        lua_State* L = lua.state().lua_state();
        CHECK(lua_getglobal(L, "ran") == LUA_TNIL);
        lua_pop(L, 1);
    }
    SECTION("a run past its deadline does not run")
    {
        LuaEngine lua{with_deadline(-1s)};
        CHECK_THROWS_WITH(lua.run_script("return 1"), ContainsSubstring("exceeded its time limit"));
        CHECK(lua.abort_reason() == AbortReason::Timeout);
    }
    SECTION("a cancellation during a short run is not lost")
    {
        // Polls before compiling and before running pass; the chunk is too short for the count
        // hook, so only the poll at the end sees the cancellation.
        int polls = 0;
        LuaEngine::PipelineOptions options;
        options.cancel_requested = [&polls] { return ++polls > 2; };
        LuaEngine lua{std::move(options)};
        CHECK_THROWS_WITH(
            lua.run_script("ran = true return 1"),
            ContainsSubstring("was cancelled")
        );
        CHECK(lua.abort_reason() == AbortReason::Cancelled);
        CHECK(polls == 3);
        lua_State* L = lua.state().lua_state();
        CHECK(lua_getglobal(L, "ran") == LUA_TBOOLEAN);
        lua_pop(L, 1);
    }
    SECTION("a normal run returns its results")
    {
        LuaEngine lua{with_deadline(1h)};
        CHECK(lua.run_script("return 1 + 1").get<int>() == 2);
        CHECK_THROWS(lua.run_script("error('plugin failed')"));
        CHECK_THROWS(lua.run_script("this is not Lua"));
        CHECK(lua.abort_reason() == AbortReason::None);
    }
}

TEST_CASE("run_file polls cancellation and deadline at its boundaries", "[lua][sandbox][limits]")
{
    namespace fs        = std::filesystem;
    const fs::path dir  = fs::temp_directory_path() / "slic3r-biz-lua-tests-run-file";
    const fs::path good = dir / "good.lua";
    const fs::path bad  = dir / "bad.lua";
    const fs::path none = dir / "missing.lua";
    fs::create_directories(dir);
    std::ofstream(good) << "ran = true return 1 + 1";
    std::ofstream(bad) << "this is not Lua";
    fs::remove(none);

    SECTION("a cancelled run is reported as cancelled, whatever the file")
    {
        for (const fs::path& file : {good, bad, none}) {
            CAPTURE(file.string());
            LuaEngine::PipelineOptions options;
            options.cancel_requested = [] { return true; };
            LuaEngine lua{std::move(options)};
            CHECK_THROWS_WITH(lua.run_file(file.string()), ContainsSubstring("was cancelled"));
            CHECK(lua.abort_reason() == AbortReason::Cancelled);
            lua_State* L = lua.state().lua_state();
            CHECK(lua_getglobal(L, "ran") == LUA_TNIL);
            lua_pop(L, 1);
        }
    }
    SECTION("a run past its deadline is reported as a timeout, whatever the file")
    {
        for (const fs::path& file : {good, bad, none}) {
            CAPTURE(file.string());
            LuaEngine lua{with_deadline(-1s)};
            CHECK_THROWS_WITH(
                lua.run_file(file.string()),
                ContainsSubstring("exceeded its time limit")
            );
            CHECK(lua.abort_reason() == AbortReason::Timeout);
        }
    }
    SECTION("a cancellation during a short run is not lost")
    {
        int polls = 0;
        LuaEngine::PipelineOptions options;
        options.cancel_requested = [&polls] { return ++polls > 2; };
        LuaEngine lua{std::move(options)};
        CHECK_THROWS_WITH(lua.run_file(good.string()), ContainsSubstring("was cancelled"));
        CHECK(lua.abort_reason() == AbortReason::Cancelled);
        CHECK(polls == 3);
        lua_State* L = lua.state().lua_state();
        CHECK(lua_getglobal(L, "ran") == LUA_TBOOLEAN);
        lua_pop(L, 1);
    }
    SECTION("a normal run returns its results and reports file errors")
    {
        LuaEngine lua{with_deadline(1h)};
        CHECK(lua.run_file(good.string()).get<int>() == 2);
        CHECK_THROWS_WITH(lua.run_file(none.string()), ContainsSubstring("Could not open file"));
        CHECK_THROWS(lua.run_file(bad.string()));
        CHECK(lua.abort_reason() == AbortReason::None);
    }
    fs::remove_all(dir);
}

TEST_CASE("Argument errors of the wrapped functions name the function", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};
    for (const auto& [code, name] :
         std::vector<std::pair<std::string, std::string>>{
             {"string.format('%d', 'x')", "'string.format'"},
             {"string.format('%s %s', 1)", "'string.format'"},
             {"('%d'):format({})", "'string.format'"},
             {"string.gsub('a', 'a', true)", "'string.gsub'"},
             {"string.find('a', {})", "'string.find'"},
             {"string.match('a', 'a', 'x')", "'string.match'"},
             {"string.gmatch('a', {})", "'string.gmatch'"},
             {"string.rep('a', 'x')", "'rep'"},
             {"math.randomseed('x')", "'math.randomseed'"},
         })
    {
        CAPTURE(code);
        const RunResult result = run(lua, code);
        CHECK_FALSE(result.ok);
        CHECK_THAT(result.text, ContainsSubstring(name));
        CHECK_THAT(result.text, !ContainsSubstring("'?'"));
    }
}

TEST_CASE("run_script ignores a message handler set by the plugin", "[lua][sandbox][limits]")
{
    // sol2 keeps its default message handler in a global variable and reads it when a protected
    // call is created. A plugin replacing it with an endless function must not hang a later run:
    // Lua runs the handler of an abort raised by the count hook with hooks disabled.
    LuaEngine lua{with_deadline(500ms)};
    lua.run_script(
        "_G['sol.\xF0\x9F\x94\xA9'] = function() while true do end end "
        "function loop() while true do end end"
    );
    const auto start = Clock::now();
    CHECK_THROWS_WITH(
        lua.run_script("while true do end"),
        ContainsSubstring("exceeded its time limit")
    );
    // Host calls into plugin functions pass the handler of the engine explicitly.
    sol::protected_function loop(lua.state()["loop"].get<sol::function>(), lua.message_handler());
    const sol::protected_function_result result = loop();
    CHECK_FALSE(result.valid());
    CHECK(lua.abort_reason() == AbortReason::Timeout);
    CHECK(Clock::now() - start < 20s);
}

TEST_CASE("Runtime errors near the memory limit are reported", "[lua][sandbox][limits]")
{
    // The heap is filled with live tables up to a margin below the limit, then the script
    // raises, so the message handler (the traceback) runs with less and less memory: sometimes
    // it fits, sometimes the limit refuses its allocations and the run ends with the memory
    // limit abort. Every run must end with an error, never in a crash or a C++ object skipped
    // by longjmp.
    constexpr std::size_t limit = 2 * MiB;
    bool traceback_seen         = false;
    bool memory_abort_seen      = false;
    for (std::size_t margin = 0; margin <= 16 * 1024; margin += 256) {
        CAPTURE(margin);
        LuaEngine::PipelineOptions options;
        options.memory_limit = limit;
        LuaEngine lua{std::move(options)};
        const std::string code =
            "local message = 'plugin failed' local head "
            "while collectgarbage('count') * 1024 + "
            + std::to_string(margin) + " < " + std::to_string(limit)
            + " do head = {head} end "
              "error(message, 0)";
        try {
            lua.run_script(code);
            FAIL("the script did not fail");
        } catch (const std::exception& e) {
            const std::string what = e.what();
            if (lua.abort_reason() == AbortReason::None) {
                CHECK_THAT(what, ContainsSubstring("plugin failed"));
                CHECK_THAT(what, ContainsSubstring("stack traceback"));
                traceback_seen = true;
            } else {
                CHECK(lua.abort_reason() == AbortReason::MemoryLimit);
                CHECK_THAT(what, ContainsSubstring("exceeded its memory limit"));
                memory_abort_seen = true;
            }
        }
    }
    CHECK(traceback_seen);
    CHECK(memory_abort_seen);
}

TEST_CASE("Guarded host functions never see a refused allocation", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.memory_limit = 2 * MiB;
    LuaEngine lua{std::move(options)};
    bool completed = false;
    lua.run_native(
        [&]
        {
            lua.globals().raw_set(
                "allocate",
                lua.guard(
                    sol::make_object(
                        lua.state(),
                        sol::as_function(
                            [&lua, &completed]
                            {
                                // 4 MiB of Lua strings in native code: over the limit, never refused.
                                sol::table table = lua.state().create_table();
                                for (int i = 0; i < 64; ++i) {
                                    table
                                        .raw_set(i + 1, std::string(64 * 1024, char('a' + i % 26)));
                                }
                                completed = true;
                                return table;
                            }
                        )
                    )
                )
            );
        }
    );
    const LuaEngine::LoadResult loaded = lua.load("local t = allocate() return #t", "@test.lua");
    REQUIRE(loaded.error.empty());
    const std::optional<std::string> error = lua.call(loaded.function, {});
    CHECK(completed);
    REQUIRE(error);
    CHECK_THAT(*error, ContainsSubstring("memory"));
    CHECK(lua.abort_reason() == AbortReason::MemoryLimit);
}

TEST_CASE("Guarded host functions raise their errors in Lua", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};
    lua.run_native(
        [&]
        {
            lua.globals().raw_set(
                "fail",
                lua.guard(
                    sol::make_object(
                        lua.state(),
                        sol::as_function([] { throw LuaException("host failed"); })
                    )
                )
            );
        }
    );
    const LuaEngine::LoadResult loaded =
        lua.load("local ok, e = pcall(fail) assert(not ok) error(e, 0)", "@test.lua");
    REQUIRE(loaded.error.empty());
    const std::optional<std::string> error = lua.call(loaded.function, {});
    REQUIRE(error);
    CHECK_THAT(*error, ContainsSubstring("host failed"));
    CHECK(lua.abort_reason() == AbortReason::None);

    // A C++ exception of native code goes back to the host.
    CHECK_THROWS_WITH(
        lua.run_native([] { throw std::runtime_error("native failed"); }),
        "native failed"
    );
}

TEST_CASE("Chunks are loaded as text only", "[lua][sandbox]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};
    const LuaEngine::LoadResult binary = lua.load(std::string{"\x1bLua", 4}, "=binary");
    CHECK_THAT(binary.error, ContainsSubstring("binary"));
    const LuaEngine::LoadResult syntax = lua.load("return +", "@syntax.lua");
    CHECK_THAT(syntax.error, ContainsSubstring("syntax.lua:1:"));
    sol::object result;
    const LuaEngine::LoadResult loaded = lua.load("return 6 * 7", "@ok.lua");
    REQUIRE_FALSE(lua.call(loaded.function, {}, &result));
    CHECK(result.as<int>() == 42);
}

TEST_CASE("Host functions reserve memory before they allocate it", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.memory_limit = 8 * MiB;
    LuaEngine lua{std::move(options)};
    // Fits next to the Lua heap.
    CHECK_NOTHROW(lua.reserve_memory(MiB));
    CHECK(lua.abort_reason() == AbortReason::None);
    // Does not fit: the run is aborted like by an allocation over the limit.
    CHECK_THROWS_WITH(lua.reserve_memory(8 * MiB), ContainsSubstring("memory"));
    CHECK(lua.abort_reason() == AbortReason::MemoryLimit);
    CHECK_THROWS_AS(lua.throw_if_aborted(), LuaException);

    LuaEngine unlimited{LuaEngine::PipelineOptions{}};
    CHECK_NOTHROW(unlimited.reserve_memory(std::uint64_t{1} << 50));
    CHECK(unlimited.abort_reason() == AbortReason::None);
}

TEST_CASE(
    "Garbage does not count against the memory host functions reserve",
    "[lua][sandbox][limits]"
)
{
    LuaEngine::PipelineOptions options;
    options.memory_limit = 8 * MiB;
    LuaEngine lua{std::move(options)};
    // 3 MiB of garbage (string.rep builds the string in a buffer of the same size): Lua collects
    // it before it refuses an allocation, so does the reservation.
    const LuaEngine::LoadResult loaded =
        lua.load("local s = string.rep('x', 3 << 20)\nreturn #s", "@garbage.lua");
    REQUIRE(loaded.error.empty());
    sol::object result;
    REQUIRE_FALSE(lua.call(loaded.function, {}, &result));
    CHECK(result.as<int>() == 3 << 20);
    result = sol::object{};
    CHECK_NOTHROW(lua.reserve_memory(6 * MiB));
    CHECK(lua.abort_reason() == AbortReason::None);
    // What is referenced still counts.
    const LuaEngine::LoadResult kept = lua.load("keep = string.rep('y', 3 << 20)", "@kept.lua");
    REQUIRE_FALSE(lua.call(kept.function, {}, nullptr));
    CHECK_THROWS_WITH(lua.reserve_memory(6 * MiB), ContainsSubstring("memory"));
}

TEST_CASE("Host functions check their results against the output limit", "[lua][sandbox][limits]")
{
    LuaEngine::PipelineOptions options;
    options.output_limit = MiB;
    LuaEngine lua{std::move(options)};
    CHECK_NOTHROW(lua.check_output_size(MiB, "image.encode"));
    CHECK_THROWS_WITH(
        lua.check_output_size(MiB + 1, "image.encode"),
        ContainsSubstring("image.encode") && ContainsSubstring("exceeds the output limit")
    );
    // Not an abort: the plugin may catch it.
    CHECK(lua.abort_reason() == AbortReason::None);

    LuaEngine unlimited{LuaEngine::PipelineOptions{}};
    CHECK_NOTHROW(unlimited.check_output_size(std::uint64_t{1} << 50, "x"));
}
