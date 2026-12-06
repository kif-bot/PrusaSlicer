#include "Slic3r/Biz/Lua/LuaEngine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

using Catch::Matchers::ContainsSubstring;
using Slic3r::Biz::Lua::LuaEngine;

namespace {

/// Runs `code` and returns its string result, or the error message prefixed with "error: ".
std::string eval(LuaEngine& lua, const std::string& code)
{
    sol::protected_function_result result =
        lua.state().safe_script(code, sol::script_pass_on_error);
    if (!result.valid()) {
        const sol::error error = result;
        return std::string{"error: "} + error.what();
    }
    return result.get<std::string>();
}

} // namespace

TEST_CASE("json.encode writes sorted objects and arrays", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(
        eval(lua, "return json.encode({b = 1, a = {1, 2, 3}, c = 'x', d = true, e = json.null})")
        == R"({"a":[1,2,3],"b":1,"c":"x","d":true,"e":null})"
    );
    // The result does not depend on the insertion order.
    CHECK(
        eval(
            lua,
            "local t = {} t.z = 1 t.y = 2 t.x = 3 t['10'] = 4 t['9'] = 5 return json.encode(t)"
        )
        == R"({"10":4,"9":5,"x":3,"y":2,"z":1})"
    );
    CHECK(eval(lua, "return json.encode({})") == "{}");
    CHECK(eval(lua, "return json.encode({{}, {{}}})") == "[{},[{}]]");
    CHECK(eval(lua, "return json.encode(nil)") == "null");
    CHECK(eval(lua, "return json.encode(json.null)") == "null");
    CHECK(eval(lua, "return json.encode(false)") == "false");
    CHECK(eval(lua, "return json.encode(3)") == "3");
    CHECK(eval(lua, "return json.encode(-7)") == "-7");
    CHECK(eval(lua, "return json.encode(math.maxinteger)") == "9223372036854775807");
    CHECK(eval(lua, "return json.encode(1.5)") == "1.5");
    CHECK(eval(lua, "return json.encode(1.0)") == "1.0");
    CHECK(eval(lua, "return json.encode(0.1)") == "0.1");
    CHECK(eval(lua, "return json.encode('a\"b\\\\c\\n\\0')") == R"("a\"b\\c\n\u0000")");
    CHECK(eval(lua, "return json.encode('\\u{e9}')") == "\"\xc3\xa9\"");
    // Metamethods are ignored.
    CHECK(
        eval(
            lua,
            "return json.encode(setmetatable({a = 1}, {__index = {b = 2}, __len = function() return 5 end}))"
        )
        == R"({"a":1})"
    );
}

TEST_CASE("json.encode rejects values without a JSON form", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    const auto check_error = [&lua](const std::string& value, const std::string& message)
    {
        CAPTURE(value);
        const std::string result = eval(lua, "return json.encode(" + value + ")");
        CHECK_THAT(result, ContainsSubstring("error: "));
        CHECK_THAT(result, ContainsSubstring(message));
    };
    check_error("{1, a = 2}", "mixes array and object keys");
    check_error("{1, nil, 3}", "has holes");
    check_error("{[2] = 1}", "has holes");
    check_error("{[0] = 1}", "positive integers");
    check_error("{[-1] = 1}", "positive integers");
    check_error("{[1.5] = 1}", "positive integers");
    check_error("{[true] = 1}", "positive integers");
    check_error("{[{}] = 1}", "positive integers");
    check_error("print", "type function");
    check_error("{a = print}", "type function");
    check_error("0/0", "NaN or infinity");
    check_error("math.huge", "NaN or infinity");
    check_error("{-math.huge}", "NaN or infinity");
    check_error("'\\xff'", "not valid UTF-8");
    check_error("{a = {b = '\\xc3'}}", "not valid UTF-8");
    check_error("(function() local t = {} t.self = t return t end)()", "nesting deeper");
    check_error(
        "(function() local t = {} for i = 1, 200 do t = {t} end return t end)()",
        "nesting deeper"
    );
    CHECK_THAT(eval(lua, "return json.encode()"), ContainsSubstring("error: "));
}

TEST_CASE("json.decode reads strict JSON", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(eval(lua, R"(
        local v = json.decode([[{"a":[1,2,{"b":null}],"c":1.5,"d":"\u00e9","e":true,"f":{}}]])
        assert(v.a[1] == 1 and v.a[2] == 2 and #v.a == 3)
        assert(v.a[3].b == json.null)
        assert(v.c == 1.5 and math.type(v.c) == 'float')
        assert(v.d == '\u{e9}')
        assert(v.e == true)
        assert(next(v.f) == nil)
        assert(math.type(json.decode('1')) == 'integer')
        assert(math.type(json.decode('1e2')) == 'float' and json.decode('1e2') == 100)
        assert(json.decode('9223372036854775807') == math.maxinteger)
        assert(json.decode('-9223372036854775808') == math.mininteger)
        assert(math.type(json.decode('18446744073709551615')) == 'float')
        assert(json.decode('"x"') == 'x')
        assert(json.decode(' [ ] ')[1] == nil)
        return 'ok'
    )") == "ok");
}

TEST_CASE("json.decode rejects invalid input", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    for (const std::string input :
         {"'{'",
          "'{\"a\":1,}'",
          "'[1] x'",
          "''",
          "'nul'",
          "'{a:1}'",
          "'[1,2'",
          "'// x\\n1'",
          "'\"\\xff\"'",
          "'NaN'",
          "string.rep('[', 200) .. string.rep(']', 200)",
          "string.rep('{\"a\":', 200) .. '1' .. string.rep('}', 200)",
          "'\"' .. string.rep('a', 16 * 1024 * 1024) .. '\"'",
          "{}"})
    {
        CAPTURE(input);
        CHECK_THAT(eval(lua, "return json.decode(" + input + ")"), ContainsSubstring("error: "));
    }
    CHECK_THAT(
        eval(lua, "return json.decode(string.rep('[', 200) .. string.rep(']', 200))"),
        ContainsSubstring("nesting deeper")
    );
    // Decoded arrays keep their array mark, so 128 levels of empty arrays encode back the same.
    CHECK(
        eval(lua, "return json.encode(json.decode(string.rep('[', 128) .. string.rep(']', 128)))")
        == std::string(128, '[') + std::string(128, ']')
    );
}

TEST_CASE("json round trips", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    for (const std::string text :
         {R"({"a":[1,2.5,"x",true,false,null],"b":{"c":{"d":[]}},"e":"\u0000\t"})",
          R"([[],{},[{}],"",0,-0.5,1e+100])",
          R"("\ud83d\ude00")",
          "null",
          "123"})
    {
        CAPTURE(text);
        const std::string canonical =
            eval(lua, "return json.encode(json.decode([==[" + text + "]==]))");
        CHECK(eval(lua, "return json.encode(json.decode([==[" + canonical + "]==]))") == canonical);
    }
    CHECK(eval(lua, "return json.encode(json.decode('[[],{}]'))") == "[[],{}]");
    CHECK(eval(lua, R"(
        local v = {name = 'brick', layers = {1, 2, 3}, opts = {z = 0.2, on = true}}
        local back = json.decode(json.encode(v))
        assert(back.name == 'brick' and back.layers[3] == 3 and back.opts.z == 0.2 and back.opts.on)
        return 'ok'
    )") == "ok");
}

TEST_CASE("base64 encodes and decodes RFC 4648 vectors", "[lua][base64]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK(eval(lua, R"(
        local vectors = {[''] = '', f = 'Zg==', fo = 'Zm8=', foo = 'Zm9v', foob = 'Zm9vYg==',
                         fooba = 'Zm9vYmE=', foobar = 'Zm9vYmFy'}
        for plain, encoded in pairs(vectors) do
            assert(base64.encode(plain) == encoded, plain)
            assert(base64.decode(encoded) == plain, encoded)
        end
        local bytes = {} for i = 0, 255 do bytes[#bytes + 1] = string.char(i) end
        bytes = table.concat(bytes)
        assert(base64.decode(base64.encode(bytes)) == bytes)
        assert(base64.encode('\xfb\xff') == '+/8=')
        return 'ok'
    )") == "ok");
}

TEST_CASE("base64.decode rejects invalid input", "[lua][base64]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    for (const std::string input :
         {"Zg=", "Zg", "Zm9v!A==", "====", "Z===", "Zg==Zg==", "Zm 9v", "Zm9vZg=\\n", "Z=g="})
    {
        CAPTURE(input);
        CHECK_THAT(
            eval(lua, "return base64.decode('" + input + "')"),
            ContainsSubstring("error: ")
        );
    }
    CHECK_THAT(eval(lua, "return base64.decode({})"), ContainsSubstring("error: "));
}

TEST_CASE("Encoders respect the output limit", "[lua][json][base64]")
{
    LuaEngine::PipelineOptions options;
    options.output_limit = 1024;
    LuaEngine lua{std::move(options)};

    CHECK_THAT(
        eval(lua, "return json.encode({string.rep('a', 2000)})"),
        ContainsSubstring("exceeds the output limit")
    );
    CHECK_THAT(
        eval(lua, "return base64.encode(string.rep('a', 1000))"),
        ContainsSubstring("exceeds the output limit")
    );
    CHECK(eval(lua, "return tostring(#json.encode({string.rep('a', 1000)}))") == "1004");
    CHECK(eval(lua, "return tostring(#base64.encode(string.rep('a', 768)))") == "1024");
}

TEST_CASE("json nesting is limited to 128 levels", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    const auto arrays = [](int levels)
    {
        return "string.rep('[', "
            + std::to_string(levels)
            + ") .. string.rep(']', "
            + std::to_string(levels)
            + ")";
    };
    const auto objects = [](int levels)
    {
        return "string.rep('{\"a\":', "
            + std::to_string(levels - 1)
            + ") .. '{}' .. string.rep('}', "
            + std::to_string(levels - 1)
            + ")";
    };
    const auto nested = [](int levels)
    {
        return "(function() local t = {} for i = 2, "
            + std::to_string(levels)
            + " do t = {t} end return t end)()";
    };

    for (int levels : {1, 2, 64, 127, 128}) {
        CAPTURE(levels);
        CHECK(eval(lua, "return type(json.decode(" + arrays(levels) + "))") == "table");
        CHECK(eval(lua, "return type(json.decode(" + objects(levels) + "))") == "table");
        CHECK(eval(lua, "return type(json.encode(" + nested(levels) + "))") == "string");
    }
    for (int levels : {129, 130, 1000}) {
        CAPTURE(levels);
        CHECK_THAT(
            eval(lua, "return json.decode(" + arrays(levels) + ")"),
            ContainsSubstring("nesting deeper")
        );
        CHECK_THAT(
            eval(lua, "return json.decode(" + objects(levels) + ")"),
            ContainsSubstring("nesting deeper")
        );
        CHECK_THAT(
            eval(lua, "return json.encode(" + nested(levels) + ")"),
            ContainsSubstring("nesting deeper")
        );
    }
    // Wide values on every level of a deep document (strings, numbers and keys use stack slots).
    CHECK(eval(lua, R"(
        local function build(depth)
            local level = {name = 'level ' .. depth, values = {1, 2.5, 'x', true, json.null}}
            if depth < 127 then level.child = build(depth + 1) end
            return level
        end
        local text = json.encode(build(1))
        local back = json.decode(text)
        assert(json.encode(back) == text)
        local node, depth = back, 1
        while node.child do node, depth = node.child, depth + 1 end
        assert(depth == 127 and node.values[3] == 'x' and node.values[5] == json.null)
        return 'ok'
    )") == "ok");
}

TEST_CASE("json errors report the position", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    CHECK_THAT(eval(lua, "return json.decode('[1, 2,]')"), ContainsSubstring("at byte 7"));
    CHECK_THAT(eval(lua, "return json.decode('{\"a\" 1}')"), ContainsSubstring("expected ':'"));
    CHECK_THAT(eval(lua, "return json.decode('\"\\\\ud800\"')"), ContainsSubstring("surrogate"));
    CHECK_THAT(
        eval(lua, "return json.decode('\"a\\tb\"')"),
        ContainsSubstring("control character")
    );
    CHECK_THAT(eval(lua, "return json.decode('01')"), ContainsSubstring("unexpected data"));
    CHECK_THAT(eval(lua, "return json.decode('1.')"), ContainsSubstring("invalid number"));
    CHECK_THAT(
        eval(lua, "return json.decode(string.rep('1', 600))"),
        ContainsSubstring("too long")
    );
    CHECK(eval(lua, "return tostring(json.decode('-0.0e+1'))") == "-0.0");
    CHECK(
        eval(lua, "return json.decode('\"\\\\u00e9\\\\ud83d\\\\ude00\\\\/\"')")
        == "\xc3\xa9\xf0\x9f\x98\x80/"
    );
}

TEST_CASE("json keeps empty arrays apart from empty objects", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    // An unmarked empty table is still an object.
    CHECK(eval(lua, "return json.encode({})") == "{}");
    CHECK(eval(lua, "return json.encode({a = {}})") == R"({"a":{}})");
    // The sentinel.
    CHECK(eval(lua, "return json.encode(json.empty_array)") == "[]");
    CHECK(
        eval(lua, "return json.encode({a = json.empty_array, b = {json.empty_array}})")
        == R"({"a":[],"b":[[]]})"
    );
    CHECK(eval(lua, "assert(json.empty_array ~= json.null) return 'ok'") == "ok");
    // The mark.
    CHECK(eval(lua, "local t = {} assert(json.as_array(t) == t) return json.encode(t)") == "[]");
    CHECK(eval(lua, "return json.encode(json.as_array({1, 'x'}))") == R"([1,"x"])");
    CHECK(eval(lua, "return json.encode({json.as_array({}), {}})") == "[[],{}]");
    CHECK_THAT(
        eval(lua, "return json.encode(json.as_array({a = 1}))"),
        ContainsSubstring("marked as an array has string keys")
    );
    CHECK_THAT(
        eval(lua, "return json.encode(json.as_array({1, nil, 3}))"),
        ContainsSubstring("holes")
    );
    CHECK_THAT(eval(lua, "return json.as_array('x')"), ContainsSubstring("table expected"));
    // The mark is not visible to the plugin and survives a metatable set later.
    CHECK(eval(lua, R"(
        local t = json.as_array({})
        assert(next(t) == nil and getmetatable(t) == nil)
        setmetatable(t, {__index = function() return 1 end})
        return json.encode(t)
    )") == "[]");
    // Decoded arrays carry the mark, so [] round trips at any depth.
    for (const std::string text : {R"({"a":[],"b":[[]]})", "[]", "[[],{}]", R"([{"x":[]},[[[]]]])"})
    {
        CAPTURE(text);
        CHECK(eval(lua, "return json.encode(json.decode([==[" + text + "]==]))") == text);
    }
    // The mark belongs to the table: it stays when the plugin fills or empties the table.
    CHECK(eval(lua, "local t = json.decode('[]') t[1] = 'x' return json.encode(t)") == R"(["x"])");
    CHECK(
        eval(lua, "local t = json.decode('[1, 2]') t[2] = nil t[1] = nil return json.encode(t)")
        == "[]"
    );
    CHECK_THAT(
        eval(lua, "local t = json.decode('[]') t.k = 1 return json.encode(t)"),
        ContainsSubstring("marked as an array has string keys")
    );
    // An object stays an object when it is emptied.
    CHECK(eval(lua, R"(local t = json.decode('{"a":1}') t.a = nil return json.encode(t))") == "{}");
    // A marked table that contains itself is caught by the nesting limit.
    CHECK_THAT(
        eval(lua, "local t = json.as_array({}) t[1] = t return json.encode(t)"),
        ContainsSubstring("nesting deeper than 128 levels")
    );
    CHECK_THAT(
        eval(lua, "local t = json.decode('[[]]') t[1][1] = t return json.encode(t)"),
        ContainsSubstring("nesting deeper than 128 levels")
    );
}

TEST_CASE("json array marks do not keep their tables alive", "[lua][json][limits]")
{
    // Every mark is an entry of a weak-keyed table; without weak keys these marks alone would
    // need far more than the limit.
    LuaEngine::PipelineOptions options;
    options.memory_limit = 16 * 1024 * 1024;
    LuaEngine lua{std::move(options)};
    CHECK(eval(lua, R"(
        for i = 1, 500000 do json.as_array({}) end
        for i = 1, 2000 do json.decode('[[],[],[],[],[],[],[],[],[],[]]') end
        return 'ok'
    )") == "ok");
    CHECK(lua.abort_reason() == Slic3r::Biz::Lua::AbortReason::None);
}

TEST_CASE("json numbers keep their type and stay in range", "[lua][json]")
{
    LuaEngine lua{LuaEngine::PipelineOptions{}};

    // Numbers beyond the float range are rejected, as json.encode rejects infinities.
    CHECK_THAT(
        eval(lua, "return json.decode('1e999')"),
        ContainsSubstring("number out of range at byte 1")
    );
    CHECK_THAT(
        eval(lua, "return json.decode('[1, -1e999]')"),
        ContainsSubstring("number out of range at byte 5")
    );
    CHECK_THAT(eval(lua, "return json.decode('2e308')"), ContainsSubstring("number out of range"));
    CHECK(
        eval(lua, "return json.encode(json.decode('[1e308, -1.7976931348623157e308, 1e-999]'))")
        == "[1e+308,-1.7976931348623157e+308,0.0]"
    );
    // A number without fraction and exponent is an integer, so -0 loses its sign.
    CHECK(
        eval(lua, "return math.type(json.decode('-0')) .. ' ' .. json.encode(json.decode('-0'))")
        == "integer 0"
    );
    // Floats are written in the shortest form that reads back exactly, and stay floats.
    CHECK(
        eval(lua, "return json.encode({1.0, -0.0, 1e15, 1e16, 1e21, 1e-7, 2^63, 1/3})")
        == "[1.0,-0.0,1000000000000000.0,1e+16,1e+21,1e-07,9.223372036854776e+18,0.3333333333333333]"
    );
    CHECK(eval(lua, R"(
        for _, x in ipairs({0.1, 1/3, 1e15, 1e16, 1e21, 1e-7, 5e-324, 2.2250738585072014e-308,
                            1.7976931348623157e308, 2^53, 2^53 + 2, 2^63, -0.0, 123456.789}) do
            local back = json.decode(json.encode(x))
            assert(math.type(back) == 'float', json.encode(x))
            assert(back == x and 1 / back == 1 / x, json.encode(x))
        end
        return 'ok'
    )") == "ok");
}

TEST_CASE("json.encode checks the output limit while it writes", "[lua][json][limits]")
{
    LuaEngine::PipelineOptions options;
    options.output_limit = 1024 * 1024;
    LuaEngine lua{std::move(options)};

    // A small Lua value whose JSON form is large: the shared string is written 100000 times.
    CHECK_THAT(
        eval(
            lua,
            "local s = string.rep('a', 1000) local t = {} for i = 1, 100000 do t[i] = s end "
            "return json.encode(t)"
        ),
        ContainsSubstring("exceeds the output limit")
    );
    CHECK(
        eval(
            lua,
            "local s = string.rep('a', 1000) local t = {} for i = 1, 1000 do t[i] = s end "
            "return tostring(#json.encode(t))"
        )
        == "1003001"
    );
}
