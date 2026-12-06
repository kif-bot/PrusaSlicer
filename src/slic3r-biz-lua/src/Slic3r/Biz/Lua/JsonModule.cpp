#include "Sandbox.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

#include <fmt/format.h>

// The `json` module of the pipeline profile.
//
// json.encode(value) -> string
// nil and json.null encode as null, booleans, numbers (integers stay integers, floats are written
// in the shortest form that reads back exactly and always with a '.' or an exponent; NaN and
// infinities are rejected), strings (must be valid UTF-8) and tables. A non-empty table whose
// keys are exactly 1..n encodes as an array; a table with string keys only (or an empty table)
// encodes as an object with keys sorted bytewise, so the output does not depend on the table
// iteration order. Other tables (mixed keys, holes, other key types), functions and userdata
// are rejected. Tables are read raw (metamethods are ignored). Nesting is limited to 128
// levels, which also rejects cycles.
// json.empty_array encodes as []. json.as_array(t) marks the table t to encode as an array and
// returns t: an empty marked table encodes as [], a non-empty one must have the keys 1..n. The
// mark belongs to the table (later changes to its contents keep it) and is kept in a weak-keyed
// table in the registry, out of reach of the plugin: it is neither a key nor a metatable.
// json.decode(string) -> value
// Strict RFC 8259 JSON (no comments, UTF-8). Objects and arrays become tables, null becomes
// json.null. Every array is marked as by json.as_array, so json.encode writes [] back as []. Integers that do not fit a Lua integer become floats; numbers beyond the float
// range (such as 1e999) are rejected, so whatever json.decode returns, json.encode accepts. A
// number is an integer when it has no fraction and no exponent, so -0 decodes as the integer 0
// (use -0.0 to keep the sign). The input is limited to
// 16 MiB, the nesting to 128 levels (checked while parsing) and numbers to 511 characters.
//
// Lua is built as C, so errors are raised with longjmp. Both directions therefore work directly
// on the Lua stack, without C++ objects that own memory: the encoder writes into a Lua userdata
// buffer and the decoder builds the Lua values while it parses. All memory is counted by the
// allocator of the profile, the encoder checks the output limit while it grows its buffer, both
// poll cancellation and deadline while they work, and an error leaves only garbage for the Lua
// collector. Each function reserves the stack it needs in its own frame, level by level.

namespace Slic3r::Biz::Lua {

namespace {

/// Addresses used as unique keys and values: the registry key of the table of array marks and
/// the light userdata of json.empty_array (json.null is the NULL light userdata).
char array_marks_key = 0;
char empty_array_tag = 0;

constexpr int max_depth = 128;
/// Units of work between two checks of cancellation and deadline: one unit per value, per key
/// moved while sorting and per string_unit bytes of a string.
constexpr std::uint64_t poll_period = 0x10000;
constexpr std::size_t string_unit   = 64;
/// Largest result json.encode builds (Lua limits the size of a userdata and of a string).
constexpr std::size_t max_result_size = static_cast<std::size_t>(
    std::numeric_limits<std::size_t>::max() / 2 < static_cast<std::uint64_t>(LUA_MAXINTEGER) ?
        std::numeric_limits<std::size_t>::max() / 2 :
        static_cast<std::size_t>(LUA_MAXINTEGER)
);
/// Longest number json.decode accepts, in characters.
constexpr std::size_t max_number_length = 511;

bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

void count_work(lua_State* L, std::uint64_t& work, std::uint64_t units)
{
    const std::uint64_t before = work;
    work += units;
    if (before / poll_period != work / poll_period) {
        Sandbox::poll_or_raise(L);
    }
}

/// Length of the valid UTF-8 sequence at `s` (at most `n` bytes available), 0 if invalid.
std::size_t utf8_sequence(const unsigned char* s, std::size_t n)
{
    const unsigned char c = s[0];
    if (c < 0x80) {
        return 1;
    }
    std::size_t length = 0;
    unsigned char low  = 0x80;
    unsigned char high = 0xbf;
    if (c >= 0xc2 && c <= 0xdf) {
        length = 2;
    } else if (c >= 0xe0 && c <= 0xef) {
        length = 3;
        if (c == 0xe0) {
            low = 0xa0; // overlong
        } else if (c == 0xed) {
            high = 0x9f; // surrogates
        }
    } else if (c >= 0xf0 && c <= 0xf4) {
        length = 4;
        if (c == 0xf0) {
            low = 0x90; // overlong
        } else if (c == 0xf4) {
            high = 0x8f; // above U+10FFFF
        }
    } else {
        return 0;
    }
    if (n < length || s[1] < low || s[1] > high) {
        return 0;
    }
    for (std::size_t i = 2; i < length; ++i) {
        if (s[i] < 0x80 || s[i] > 0xbf) {
            return 0;
        }
    }
    return length;
}

// ---- json.encode ----------------------------------------------------------------------------

/// Output buffer: a full userdata kept in a fixed stack slot, replaced by a larger one to grow.
struct Output
{
    int slot{0};
    char* data{nullptr};
    std::size_t size{0};
    std::size_t capacity{0};
    std::uint64_t limit{0};
};

struct Encoder
{
    lua_State* L{nullptr};
    Output out;
    /// Stack slot of the table of array marks.
    int marks{0};
    std::uint64_t work{0};
};

/// Pushes the table of array marks (weak keys: the table -> true).
void push_array_marks(lua_State* L)
{
    lua_rawgetp(L, LUA_REGISTRYINDEX, &array_marks_key);
}

/// Whether the table at `table` is marked as an array; `marks` is the table of marks.
bool is_marked_array(lua_State* L, int marks, int table)
{
    lua_pushvalue(L, table);
    const bool marked = lua_rawget(L, marks) != LUA_TNIL;
    lua_pop(L, 1);
    return marked;
}

void reserve(Encoder& e, std::size_t extra)
{
    Output& out = e.out;
    if (extra <= out.capacity - out.size) {
        return;
    }
    if (extra > max_result_size - out.size) {
        luaL_error(e.L, "json.encode: the result is too large");
    }
    const std::size_t needed = out.size + extra;
    if (out.limit != 0 && needed > out.limit) {
        luaL_error(
            e.L,
            "json.encode: the result exceeds the output limit of %I bytes",
            static_cast<LUAI_UACINT>(out.limit)
        );
    }
    std::size_t capacity = out.capacity < 256 ? 256 : out.capacity;
    while (capacity < needed) {
        capacity = capacity > max_result_size / 2 ? needed : capacity * 2;
    }
    if (out.limit != 0 && capacity > out.limit) {
        capacity = static_cast<std::size_t>(out.limit);
    }
    auto* const grown = static_cast<char*>(lua_newuserdatauv(e.L, capacity, 0));
    if (out.size != 0) {
        std::memcpy(grown, out.data, out.size);
    }
    lua_replace(e.L, out.slot);
    out.data     = grown;
    out.capacity = capacity;
}

void write(Encoder& e, const char* text, std::size_t size)
{
    reserve(e, size);
    std::memcpy(e.out.data + e.out.size, text, size);
    e.out.size += size;
}

void write(Encoder& e, char c)
{
    reserve(e, 1);
    e.out.data[e.out.size++] = c;
}

void write_string(Encoder& e, const char* text, std::size_t size)
{
    static constexpr char hex[] = "0123456789abcdef";
    const auto* s               = reinterpret_cast<const unsigned char*>(text);
    write(e, '"');
    std::size_t run = 0; // start of the bytes not written yet
    std::size_t i   = 0;
    while (i < size) {
        const unsigned char c = s[i];
        if (c >= 0x20 && c != '"' && c != '\\' && c < 0x80) {
            ++i;
            continue;
        }
        if (c >= 0x80) {
            const std::size_t length = utf8_sequence(s + i, size - i);
            if (length == 0) {
                luaL_error(e.L, "json.encode: a string is not valid UTF-8");
            }
            i += length;
            continue;
        }
        write(e, text + run, i - run);
        char escape[6]          = {'\\', 0, 0, 0, 0, 0};
        std::size_t escape_size = 2;
        switch (c) {
        case '"':
            escape[1] = '"';
            break;
        case '\\':
            escape[1] = '\\';
            break;
        case '\b':
            escape[1] = 'b';
            break;
        case '\f':
            escape[1] = 'f';
            break;
        case '\n':
            escape[1] = 'n';
            break;
        case '\r':
            escape[1] = 'r';
            break;
        case '\t':
            escape[1] = 't';
            break;
        default:
            escape[1]   = 'u';
            escape[2]   = '0';
            escape[3]   = '0';
            escape[4]   = hex[c >> 4];
            escape[5]   = hex[c & 0xf];
            escape_size = 6;
            break;
        }
        write(e, escape, escape_size);
        run = ++i;
    }
    write(e, text + run, size - run);
    write(e, '"');
    count_work(e.L, e.work, 1 + size / string_unit);
}

void encode_value(Encoder& e, int index, int depth);

struct ObjectKey
{
    const char* text;
    std::size_t size;
    lua_Integer slot; // index in the table of keys, which keeps the string alive
};

bool key_less(const ObjectKey& a, const ObjectKey& b)
{
    const int order = std::memcmp(a.text, b.text, a.size < b.size ? a.size : b.size);
    return order < 0 || (order == 0 && a.size < b.size);
}

/// Heap sort with periodic polling (a table can have millions of keys).
void sort_keys(Encoder& e, ObjectKey* keys, std::size_t count)
{
    const auto sift_down = [&e, keys](std::size_t root, std::size_t end)
    {
        for (;;) {
            std::size_t child = 2 * root + 1;
            if (child >= end) {
                return;
            }
            if (child + 1 < end && key_less(keys[child], keys[child + 1])) {
                ++child;
            }
            if (!key_less(keys[root], keys[child])) {
                return;
            }
            const ObjectKey swapped = keys[root];
            keys[root]              = keys[child];
            keys[child]             = swapped;
            root                    = child;
            count_work(e.L, e.work, 1);
        }
    };
    for (std::size_t i = count / 2; i-- > 0;) {
        sift_down(i, count);
    }
    for (std::size_t end = count; end > 1; --end) {
        const ObjectKey swapped = keys[0];
        keys[0]                 = keys[end - 1];
        keys[end - 1]           = swapped;
        sift_down(0, end - 1);
    }
}

void encode_table(Encoder& e, int table, int depth)
{
    lua_State* L = e.L;
    if (depth >= max_depth) {
        luaL_error(L, "json.encode: nesting deeper than %d levels (or a cycle)", max_depth);
    }
    // The keys table, the key array, a key and a value, plus the slots luaL_error may use.
    luaL_checkstack(L, 6, "json.encode");
    lua_Integer integer_keys    = 0;
    lua_Integer max_integer_key = 0;
    lua_Integer string_keys     = 0;
    lua_pushnil(L);
    while (lua_next(L, table) != 0) {
        lua_pop(L, 1);
        if (lua_type(L, -1) == LUA_TSTRING) {
            ++string_keys;
        } else if (lua_isinteger(L, -1) && lua_tointeger(L, -1) > 0) {
            ++integer_keys;
            if (lua_tointeger(L, -1) > max_integer_key) {
                max_integer_key = lua_tointeger(L, -1);
            }
        } else {
            luaL_error(
                L,
                "json.encode: table keys must be strings or positive integers, got %s",
                luaL_typename(L, -1)
            );
        }
        count_work(L, e.work, 1);
    }
    const bool marked = is_marked_array(L, e.marks, table);
    if (marked && string_keys > 0) {
        luaL_error(L, "json.encode: a table marked as an array has string keys");
    }
    if (integer_keys > 0 && string_keys > 0) {
        luaL_error(L, "json.encode: a table mixes array and object keys");
    }
    if (integer_keys > 0 || marked) {
        if (max_integer_key != integer_keys) {
            luaL_error(L, "json.encode: an array has holes");
        }
        write(e, '[');
        for (lua_Integer i = 1; i <= integer_keys; ++i) {
            if (i > 1) {
                write(e, ',');
            }
            lua_rawgeti(L, table, i);
            encode_value(e, lua_gettop(L), depth + 1);
            lua_pop(L, 1);
        }
        write(e, ']');
        return;
    }

    // Collect the keys in a Lua table (which keeps them alive) and sort pointers to them.
    const auto count = static_cast<std::size_t>(string_keys);
    lua_createtable(
        L,
        static_cast<int>(string_keys < std::numeric_limits<int>::max() ? string_keys : 0),
        0
    );
    const int key_table = lua_gettop(L);
    auto* const keys = static_cast<ObjectKey*>(lua_newuserdatauv(L, count * sizeof(ObjectKey), 0));
    std::size_t collected = 0;
    lua_pushnil(L);
    while (lua_next(L, table) != 0) {
        lua_pop(L, 1);
        lua_pushvalue(L, -1);
        lua_rawseti(L, key_table, static_cast<lua_Integer>(collected + 1));
        ObjectKey& key = keys[collected++];
        key.text       = lua_tolstring(L, -1, &key.size);
        key.slot       = static_cast<lua_Integer>(collected);
        count_work(L, e.work, 1);
    }
    sort_keys(e, keys, count);

    write(e, '{');
    for (std::size_t i = 0; i < count; ++i) {
        if (i > 0) {
            write(e, ',');
        }
        write_string(e, keys[i].text, keys[i].size);
        write(e, ':');
        lua_rawgeti(L, key_table, keys[i].slot);
        lua_rawget(L, table);
        encode_value(e, lua_gettop(L), depth + 1);
        lua_pop(L, 1);
    }
    write(e, '}');
    lua_pop(L, 2);
}

void encode_value(Encoder& e, int index, int depth)
{
    lua_State* L = e.L;
    count_work(L, e.work, 1);
    switch (lua_type(L, index)) {
    case LUA_TNIL:
        write(e, "null", 4);
        return;
    case LUA_TBOOLEAN:
        if (lua_toboolean(L, index) != 0) {
            write(e, "true", 4);
        } else {
            write(e, "false", 5);
        }
        return;
    case LUA_TNUMBER: {
        char number[64];
        char* end = number;
        if (lua_isinteger(L, index)) {
            end = std::to_chars(number, number + sizeof(number), lua_tointeger(L, index)).ptr;
        } else {
            const double value = lua_tonumber(L, index);
            if (!std::isfinite(value)) {
                luaL_error(L, "json.encode: cannot encode NaN or infinity");
            }
            // The shortest representation that reads back exactly. A float keeps a '.' or an
            // exponent, so it decodes as a float again.
            end = fmt::format_to_n(number, sizeof(number) - 2, "{}", value).out;
            if (std::find_if_not(number, end, [](char c) { return c == '-' || is_digit(c); })
                == end)
            {
                *end++ = '.';
                *end++ = '0';
            }
        }
        write(e, number, static_cast<std::size_t>(end - number));
        return;
    }
    case LUA_TSTRING: {
        std::size_t size = 0;
        const char* text = lua_tolstring(L, index, &size);
        write_string(e, text, size);
        return;
    }
    case LUA_TLIGHTUSERDATA:
        if (lua_touserdata(L, index) == nullptr) {
            write(e, "null", 4);
            return;
        }
        if (lua_touserdata(L, index) == &empty_array_tag) {
            write(e, "[]", 2);
            return;
        }
        break;
    case LUA_TTABLE:
        encode_table(e, index, depth);
        return;
    default:
        break;
    }
    luaL_error(L, "json.encode: cannot encode a value of type %s", luaL_typename(L, index));
}

int encode(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    luaL_checkany(L, 1);
    lua_settop(L, 1);
    luaL_checkstack(L, 5, "json.encode");
    Encoder e;
    e.L         = L;
    e.out.limit = Sandbox::of(L).options().output_limit;
    push_array_marks(L);
    e.marks = lua_gettop(L);
    lua_pushnil(L); // the slot of the output buffer
    e.out.slot = lua_gettop(L);
    encode_value(e, 1, 0);
    lua_pushlstring(L, e.out.data, e.out.size);
    return 1;
}

// ---- json.decode ----------------------------------------------------------------------------

struct Decoder
{
    lua_State* L{nullptr};
    const char* begin{nullptr};
    const char* p{nullptr};
    const char* end{nullptr};
    /// Stack slot of the table of array marks.
    int marks{0};
    std::uint64_t work{0};
};

std::size_t offset(const Decoder& d)
{
    return static_cast<std::size_t>(d.p - d.begin);
}

[[noreturn]] void fail(Decoder& d, const char* what)
{
    luaL_error(
        d.L,
        "json.decode: %s at byte %I",
        what,
        static_cast<LUAI_UACINT>(d.p - d.begin + 1)
    );
    // luaL_error does not return.
    std::abort();
}

void skip_whitespace(Decoder& d)
{
    while (d.p != d.end && (*d.p == ' ' || *d.p == '\t' || *d.p == '\n' || *d.p == '\r')) {
        ++d.p;
    }
}

void expect_literal(Decoder& d, const char* literal, std::size_t size)
{
    if (static_cast<std::size_t>(d.end - d.p) < size || std::memcmp(d.p, literal, size) != 0) {
        fail(d, "invalid literal");
    }
    d.p += size;
}

void parse_number(Decoder& d)
{
    const char* const start = d.p;
    const auto digits       = [&d]()
    {
        const char* const first = d.p;
        while (d.p != d.end && is_digit(*d.p)) {
            ++d.p;
        }
        return d.p != first;
    };
    if (d.p != d.end && *d.p == '-') {
        ++d.p;
    }
    if (d.p != d.end && *d.p == '0') {
        ++d.p;
    } else if (!digits()) {
        fail(d, "invalid number");
    }
    if (d.p != d.end && *d.p == '.') {
        ++d.p;
        if (!digits()) {
            fail(d, "invalid number");
        }
    }
    if (d.p != d.end && (*d.p == 'e' || *d.p == 'E')) {
        ++d.p;
        if (d.p != d.end && (*d.p == '+' || *d.p == '-')) {
            ++d.p;
        }
        if (!digits()) {
            fail(d, "invalid number");
        }
    }
    const auto length = static_cast<std::size_t>(d.p - start);
    if (length > max_number_length) {
        d.p = start;
        fail(d, "number too long");
    }
    char number[max_number_length + 1];
    std::memcpy(number, start, length);
    number[length] = '\0';
    // Lua's own conversion: integers that do not fit become floats; independent of the locale.
    if (lua_stringtonumber(d.L, number) == 0) {
        d.p = start;
        fail(d, "invalid number");
    }
    if (!lua_isinteger(d.L, -1) && !std::isfinite(lua_tonumber(d.L, -1))) {
        // json.encode rejects infinities, so a decoded value always encodes again.
        lua_pop(d.L, 1);
        d.p = start;
        fail(d, "number out of range");
    }
}

unsigned parse_hex4(Decoder& d)
{
    if (d.end - d.p < 4) {
        fail(d, "invalid \\u escape");
    }
    unsigned value = 0;
    for (int i = 0; i < 4; ++i) {
        const char c = *d.p++;
        value <<= 4;
        if (c >= '0' && c <= '9') {
            value |= static_cast<unsigned>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value |= static_cast<unsigned>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            value |= static_cast<unsigned>(c - 'A' + 10);
        } else {
            --d.p;
            fail(d, "invalid \\u escape");
        }
    }
    return value;
}

void add_utf8(luaL_Buffer& buffer, unsigned code)
{
    if (code < 0x80) {
        luaL_addchar(&buffer, static_cast<char>(code));
    } else if (code < 0x800) {
        luaL_addchar(&buffer, static_cast<char>(0xc0 | (code >> 6)));
        luaL_addchar(&buffer, static_cast<char>(0x80 | (code & 0x3f)));
    } else if (code < 0x10000) {
        luaL_addchar(&buffer, static_cast<char>(0xe0 | (code >> 12)));
        luaL_addchar(&buffer, static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        luaL_addchar(&buffer, static_cast<char>(0x80 | (code & 0x3f)));
    } else {
        luaL_addchar(&buffer, static_cast<char>(0xf0 | (code >> 18)));
        luaL_addchar(&buffer, static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
        luaL_addchar(&buffer, static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        luaL_addchar(&buffer, static_cast<char>(0x80 | (code & 0x3f)));
    }
}

/// Parses a string starting at the opening quote and pushes it.
void parse_string(Decoder& d)
{
    ++d.p; // opening quote
    luaL_Buffer buffer;
    luaL_buffinit(d.L, &buffer);
    const char* run = d.p;
    // An offset, not a pointer: a pointer string_unit bytes ahead could point past the input.
    std::size_t next_poll = offset(d) + string_unit;
    for (;;) {
        if (offset(d) >= next_poll) {
            // Long strings count one unit of work per string_unit bytes.
            count_work(d.L, d.work, 1);
            next_poll = offset(d) + string_unit;
        }
        if (d.p == d.end) {
            fail(d, "unterminated string");
        }
        const auto c = static_cast<unsigned char>(*d.p);
        if (c == '"' || c == '\\') {
            luaL_addlstring(&buffer, run, static_cast<std::size_t>(d.p - run));
            if (c == '"') {
                ++d.p;
                break;
            }
            ++d.p;
            if (d.p == d.end) {
                fail(d, "unterminated string");
            }
            switch (*d.p++) {
            case '"':
                luaL_addchar(&buffer, '"');
                break;
            case '\\':
                luaL_addchar(&buffer, '\\');
                break;
            case '/':
                luaL_addchar(&buffer, '/');
                break;
            case 'b':
                luaL_addchar(&buffer, '\b');
                break;
            case 'f':
                luaL_addchar(&buffer, '\f');
                break;
            case 'n':
                luaL_addchar(&buffer, '\n');
                break;
            case 'r':
                luaL_addchar(&buffer, '\r');
                break;
            case 't':
                luaL_addchar(&buffer, '\t');
                break;
            case 'u': {
                unsigned code = parse_hex4(d);
                if (code >= 0xdc00 && code <= 0xdfff) {
                    fail(d, "unpaired surrogate in a \\u escape");
                }
                if (code >= 0xd800 && code <= 0xdbff) {
                    if (d.end - d.p < 2 || d.p[0] != '\\' || d.p[1] != 'u') {
                        fail(d, "unpaired surrogate in a \\u escape");
                    }
                    d.p += 2;
                    const unsigned low = parse_hex4(d);
                    if (low < 0xdc00 || low > 0xdfff) {
                        fail(d, "unpaired surrogate in a \\u escape");
                    }
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                }
                add_utf8(buffer, code);
                break;
            }
            default:
                --d.p;
                fail(d, "invalid escape in a string");
            }
            run = d.p;
            continue;
        }
        if (c < 0x20) {
            fail(d, "control character in a string");
        }
        if (c >= 0x80) {
            const std::size_t length = utf8_sequence(
                reinterpret_cast<const unsigned char*>(d.p),
                static_cast<std::size_t>(d.end - d.p)
            );
            if (length == 0) {
                fail(d, "a string is not valid UTF-8");
            }
            d.p += length;
        } else {
            ++d.p;
        }
    }
    luaL_pushresult(&buffer);
}

void parse_value(Decoder& d, int depth);

void check_depth(Decoder& d, int depth)
{
    if (depth >= max_depth) {
        luaL_error(d.L, "json.decode: nesting deeper than %d levels", max_depth);
    }
    // The new table, a key and a value (or the slots of a string buffer), plus luaL_error.
    luaL_checkstack(d.L, 6, "json.decode");
}

void parse_array(Decoder& d, int depth)
{
    check_depth(d, depth);
    ++d.p; // [
    lua_newtable(d.L);
    // Marked like json.as_array, so an empty array encodes as [] again.
    lua_pushvalue(d.L, -1);
    lua_pushboolean(d.L, 1);
    lua_rawset(d.L, d.marks);
    skip_whitespace(d);
    if (d.p != d.end && *d.p == ']') {
        ++d.p;
        return;
    }
    for (lua_Integer index = 1;; ++index) {
        parse_value(d, depth + 1);
        lua_rawseti(d.L, -2, index);
        skip_whitespace(d);
        if (d.p != d.end && *d.p == ',') {
            ++d.p;
            continue;
        }
        if (d.p != d.end && *d.p == ']') {
            ++d.p;
            return;
        }
        fail(d, "expected ',' or ']'");
    }
}

void parse_object(Decoder& d, int depth)
{
    check_depth(d, depth);
    ++d.p; // {
    lua_newtable(d.L);
    skip_whitespace(d);
    if (d.p != d.end && *d.p == '}') {
        ++d.p;
        return;
    }
    for (;;) {
        skip_whitespace(d);
        if (d.p == d.end || *d.p != '"') {
            fail(d, "expected a string key");
        }
        parse_string(d);
        skip_whitespace(d);
        if (d.p == d.end || *d.p != ':') {
            fail(d, "expected ':'");
        }
        ++d.p;
        parse_value(d, depth + 1);
        // Duplicate keys: the last value wins.
        lua_rawset(d.L, -3);
        skip_whitespace(d);
        if (d.p != d.end && *d.p == ',') {
            ++d.p;
            continue;
        }
        if (d.p != d.end && *d.p == '}') {
            ++d.p;
            return;
        }
        fail(d, "expected ',' or '}'");
    }
}

void parse_value(Decoder& d, int depth)
{
    count_work(d.L, d.work, 1);
    skip_whitespace(d);
    if (d.p == d.end) {
        fail(d, "unexpected end of input");
    }
    switch (*d.p) {
    case '{':
        parse_object(d, depth);
        return;
    case '[':
        parse_array(d, depth);
        return;
    case '"':
        parse_string(d);
        return;
    case 't':
        expect_literal(d, "true", 4);
        lua_pushboolean(d.L, 1);
        return;
    case 'f':
        expect_literal(d, "false", 5);
        lua_pushboolean(d.L, 0);
        return;
    case 'n':
        expect_literal(d, "null", 4);
        lua_pushlightuserdata(d.L, nullptr);
        return;
    default:
        if (*d.p == '-' || is_digit(*d.p)) {
            parse_number(d);
            return;
        }
        fail(d, "unexpected character");
    }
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
    lua_settop(L, 1);
    luaL_checkstack(L, 7, "json.decode");
    push_array_marks(L);
    Decoder d;
    d.L     = L;
    d.begin = text;
    d.p     = text;
    d.end   = text + size;
    d.marks = lua_gettop(L);
    parse_value(d, 0);
    skip_whitespace(d);
    if (d.p != d.end) {
        fail(d, "unexpected data after the value");
    }
    return 1;
}

int as_array(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    push_array_marks(L);
    lua_pushvalue(L, 1);
    lua_pushboolean(L, 1);
    lua_rawset(L, 2);
    lua_settop(L, 1);
    return 1;
}

} // namespace

void open_json(lua_State* L)
{
    // The table of array marks: weak keys, so a mark does not keep its table alive.
    lua_newtable(L);
    lua_createtable(L, 0, 1);
    lua_pushliteral(L, "k");
    lua_setfield(L, -2, "__mode");
    lua_setmetatable(L, -2);
    lua_rawsetp(L, LUA_REGISTRYINDEX, &array_marks_key);

    lua_createtable(L, 0, 5);
    lua_pushcfunction(L, encode);
    lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, decode);
    lua_setfield(L, -2, "decode");
    lua_pushcfunction(L, as_array);
    lua_setfield(L, -2, "as_array");
    lua_pushlightuserdata(L, nullptr);
    lua_setfield(L, -2, "null");
    lua_pushlightuserdata(L, &empty_array_tag);
    lua_setfield(L, -2, "empty_array");
    lua_setglobal(L, "json");
}

} // namespace Slic3r::Biz::Lua
