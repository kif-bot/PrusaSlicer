#include "Sandbox.hpp"

#include <cstdint>

#include <boost/beast/core/detail/base64.hpp>

// The `base64` module of the pipeline profile (standard alphabet, RFC 4648).
//
// base64.encode(bytes) -> string, padded with '='.
// base64.decode(string) -> bytes; the input must be padded and must not contain whitespace or
// characters outside the alphabet.
//
// The results are built in Lua buffers, so they count against the memory limit and no C++ object
// is alive when Lua raises an error.

namespace Slic3r::Biz::Lua {

namespace {

namespace base64 = boost::beast::detail::base64;

bool is_base64_char(char c)
{
    return (c >= 'A' && c <= 'Z')
        || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9')
        || c == '+'
        || c == '/';
}

int encode(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size               = 0;
    const char* data               = luaL_checklstring(L, 1, &size);
    const std::size_t encoded_size = base64::encoded_size(size);
    Sandbox::check_output_size(L, encoded_size, "base64.encode");
    luaL_Buffer buffer;
    char* out                 = luaL_buffinitsize(L, &buffer, encoded_size);
    const std::size_t written = base64::encode(out, data, size);
    luaL_pushresultsize(&buffer, written);
    return 1;
}

int decode(lua_State* L)
{
    Sandbox::raise_if_aborted(L);
    std::size_t size = 0;
    const char* text = luaL_checklstring(L, 1, &size);
    if (size % 4 != 0) {
        return luaL_error(L, "base64.decode: the length of the input is not a multiple of 4");
    }
    std::size_t padding = 0;
    if (size > 0 && text[size - 1] == '=') {
        padding = text[size - 2] == '=' ? 2 : 1;
    }
    for (std::size_t i = 0; i < size - padding; ++i) {
        if (!is_base64_char(text[i])) {
            return luaL_error(
                L,
                "base64.decode: invalid character at position %I",
                static_cast<LUAI_UACINT>(i + 1)
            );
        }
    }
    luaL_Buffer buffer;
    char* out                 = luaL_buffinitsize(L, &buffer, base64::decoded_size(size));
    const std::size_t written = base64::decode(out, text, size).first;
    luaL_pushresultsize(&buffer, written);
    return 1;
}

} // namespace

void open_base64(lua_State* L)
{
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, encode);
    lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, decode);
    lua_setfield(L, -2, "decode");
    lua_setglobal(L, "base64");
}

} // namespace Slic3r::Biz::Lua
