#include "GCodePostProcessorModules.hpp"
#include "LuaArguments.hpp"

#include "libslic3r/GCode/ThumbnailCodec.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r::App::Lua {

namespace {

using Biz::Lua::AbortReason;
using Biz::Lua::LuaEngine;
using Biz::Lua::LuaException;

// The key of the metatable of the images in the registry, which plugins cannot reach.
constexpr const char* IMAGE_METATABLE{"Slic3r.PostProcessor.Image"};
// The largest encoded image image.decode() reads.
constexpr size_t MAX_ENCODED_SIZE{size_t{256} << 20};

/**
 * @brief The start of the memory of an image userdata; the RGBA pixels follow, row by row from
 * the top.
 */
struct ImageHeader
{
    uint32_t width;
    uint32_t height;
};

// The pixels follow the header without padding at a suitably aligned offset.
static_assert(sizeof(ImageHeader) == 8);

unsigned char* pixels(ImageHeader* image)
{
    return reinterpret_cast<unsigned char*>(image) + sizeof(ImageHeader);
}

const unsigned char* pixels(const ImageHeader* image)
{
    return reinterpret_cast<const unsigned char*>(image) + sizeof(ImageHeader);
}

uint64_t pixel_bytes(const uint64_t width, const uint64_t height)
{
    return width * height * 4;
}

// ---- C functions of the image type --------------------------------------------------------
//
// They raise errors with luaL_error only and keep no C++ objects, so they need no guard. The
// pipeline profile raises a pending abort at the next instruction.

ImageHeader* check_image(lua_State* L, const int index)
{
    void* image{luaL_testudata(L, index, IMAGE_METATABLE)};
    if (image == nullptr) {
        luaL_error(L, "Expected an image (use img:method(...))");
    }
    return static_cast<ImageHeader*>(image);
}

// An integer argument; a number given as a string or with a fraction is an error.
lua_Integer check_integer(lua_State* L, const int index, const char* what)
{
    if (lua_type(L, index) != LUA_TNUMBER) {
        luaL_error(L, "%s must be a number", what);
    }
    int is_integer{0};
    const lua_Integer value{lua_tointegerx(L, index, &is_integer)};
    if (is_integer == 0) {
        luaL_error(L, "%s must be an integer", what);
    }
    return value;
}

// The offset of the pixel at the coordinates of arguments 2 and 3.
size_t check_pixel(lua_State* L, const ImageHeader* image)
{
    const lua_Integer x{check_integer(L, 2, "x")};
    const lua_Integer y{check_integer(L, 3, "y")};
    if (x < 0 || y < 0 || x >= lua_Integer(image->width) || y >= lua_Integer(image->height)) {
        luaL_error(
            L,
            "The pixel (%I, %I) is outside of the image of %d x %d pixels",
            static_cast<LUAI_UACINT>(x),
            static_cast<LUAI_UACINT>(y),
            int(image->width),
            int(image->height)
        );
    }
    return (size_t(y) * image->width + size_t(x)) * 4;
}

int image_get(lua_State* L)
{
    const ImageHeader* image{check_image(L, 1)};
    const unsigned char* pixel{pixels(image) + check_pixel(L, image)};
    for (int i = 0; i < 4; ++i) {
        lua_pushinteger(L, pixel[i]);
    }
    return 4;
}

int image_set(lua_State* L)
{
    ImageHeader* image{check_image(L, 1)};
    const size_t offset{check_pixel(L, image)};
    static const char* const names[]{"r", "g", "b", "a"};
    unsigned char channels[4]{0, 0, 0, 255};
    for (int i = 0; i < 4; ++i) {
        if (i == 3 && lua_isnoneornil(L, 7)) {
            break;
        }
        const lua_Integer value{check_integer(L, 4 + i, names[i])};
        if (value < 0 || value > 255) {
            luaL_error(L, "%s must be 0 to 255", names[i]);
        }
        channels[i] = static_cast<unsigned char>(value);
    }
    std::memcpy(pixels(image) + offset, channels, 4);
    return 0;
}

// __index: upvalue 1 is the table of the methods.
int image_index(lua_State* L)
{
    const ImageHeader* image{check_image(L, 1)};
    if (lua_type(L, 2) == LUA_TSTRING) {
        const char* key{lua_tostring(L, 2)};
        if (std::strcmp(key, "width") == 0) {
            lua_pushinteger(L, image->width);
            return 1;
        }
        if (std::strcmp(key, "height") == 0) {
            lua_pushinteger(L, image->height);
            return 1;
        }
    }
    lua_settop(L, 2);
    lua_rawget(L, lua_upvalueindex(1));
    return 1;
}

int image_newindex(lua_State* L)
{
    return luaL_error(L, "An image cannot be changed by assignment, use img:set()");
}

// ---- Native helpers -----------------------------------------------------------------------

ImageHeader* image_arg(lua_State* L, const sol::object& object)
{
    if (lua_checkstack(L, 1) == 0) {
        throw LuaException{"The Lua stack is full"};
    }
    object.push(L);
    void* image{luaL_testudata(L, -1, IMAGE_METATABLE)};
    lua_pop(L, 1);
    if (image == nullptr) {
        throw LuaException{"Expected an image"};
    }
    // The userdata stays where it is while `object` refers to it.
    return static_cast<ImageHeader*>(image);
}

void check_size(const int64_t width, const int64_t height)
{
    if (width < 1
        || height < 1
        || width > IMAGE_MAX_SIDE
        || height > IMAGE_MAX_SIDE
        || uint64_t(width) * uint64_t(height) > IMAGE_MAX_PIXELS)
    {
        throw LuaException{fmt::format(
            "The image size {} x {} is invalid: 1 to {} pixels per side and at most {} pixels",
            width,
            height,
            IMAGE_MAX_SIDE,
            IMAGE_MAX_PIXELS
        )};
    }
}

/**
 * @brief A new image with all pixels 0 (transparent black), and its memory. Charged to the
 * memory limit before it is allocated.
 */
std::pair<sol::object, ImageHeader*>
new_image(LuaEngine& engine, const uint32_t width, const uint32_t height)
{
    check_size(width, height);
    const uint64_t size{sizeof(ImageHeader) + pixel_bytes(width, height)};
    engine.reserve_memory(size);
    lua_State* L{engine.state().lua_state()};
    if (lua_checkstack(L, 2) == 0) {
        throw LuaException{"The Lua stack is full"};
    }
    auto* image{static_cast<ImageHeader*>(lua_newuserdatauv(L, size_t(size), 0))};
    image->width  = width;
    image->height = height;
    std::memset(pixels(image), 0, size_t(pixel_bytes(width, height)));
    luaL_setmetatable(L, IMAGE_METATABLE);
    sol::object object{L, -1};
    lua_pop(L, 1);
    return {std::move(object), image};
}

std::optional<Domain::GCodeThumbnailsFormat> format_from_name(const std::string& name)
{
    if (name == "png") {
        return Domain::GCodeThumbnailsFormat::PNG;
    }
    if (name == "jpg") {
        return Domain::GCodeThumbnailsFormat::JPG;
    }
    if (name == "qoi") {
        return Domain::GCodeThumbnailsFormat::QOI;
    }
    return std::nullopt;
}

/**
 * The weights of the source pixels of each target pixel along one axis of an area-weighted
 * resize: the target pixel i covers [i * source, (i + 1) * source) in units in which a source
 * pixel j covers [j * target, (j + 1) * target). The weights of a target pixel add up to
 * `source`.
 */
struct AxisWeights
{
    std::vector<uint32_t> first;
    // Offsets into `weights` of each target pixel, one more than the target pixels.
    std::vector<size_t> offsets;
    std::vector<uint32_t> weights;
};

AxisWeights axis_weights(const uint32_t source, const uint32_t target)
{
    AxisWeights axis;
    axis.offsets.push_back(0);
    for (uint64_t i = 0; i < target; ++i) {
        const uint64_t begin{i * source};
        const uint64_t end{begin + source};
        const uint64_t first{begin / target};
        axis.first.push_back(uint32_t(first));
        for (uint64_t j = first; j * target < end; ++j) {
            const uint64_t overlap{std::min(end, (j + 1) * target) - std::max(begin, j * target)};
            axis.weights.push_back(uint32_t(overlap));
        }
        axis.offsets.push_back(axis.weights.size());
    }
    return axis;
}

/**
 * Resizes with an area-weighted filter on premultiplied alpha, in integer arithmetic: the same
 * result on every platform.
 */
sol::object resize(
    LuaEngine& engine,
    const sol::object& self,
    const sol::object& width_object,
    const sol::object& height_object
)
{
    lua_State* L{engine.state().lua_state()};
    const ImageHeader* source{image_arg(L, self)};
    const int64_t width{integer_arg(width_object, "The width")};
    const int64_t height{integer_arg(height_object, "The height")};
    check_size(width, height);
    const AxisWeights columns{axis_weights(source->width, uint32_t(width))};
    const AxisWeights rows{axis_weights(source->height, uint32_t(height))};
    auto [result, target] = new_image(engine, uint32_t(width), uint32_t(height));
    // `self` keeps the source alive, and a userdata never moves.
    const unsigned char* in{pixels(source)};
    unsigned char* out{pixels(target)};
    const uint64_t total{uint64_t(source->width) * source->height};
    for (uint32_t y = 0; y < target->height; ++y) {
        engine.throw_if_aborted();
        for (uint32_t x = 0; x < target->width; ++x) {
            uint64_t alpha{0};
            uint64_t color[3]{0, 0, 0};
            for (size_t r = rows.offsets[y]; r < rows.offsets[y + 1]; ++r) {
                const size_t sy{rows.first[y] + (r - rows.offsets[y])};
                for (size_t c = columns.offsets[x]; c < columns.offsets[x + 1]; ++c) {
                    const size_t sx{columns.first[x] + (c - columns.offsets[x])};
                    const uint64_t weight{uint64_t(rows.weights[r]) * columns.weights[c]};
                    const unsigned char* pixel{in + (sy * source->width + sx) * 4};
                    const uint64_t a{weight * pixel[3]};
                    alpha += a;
                    for (int i = 0; i < 3; ++i) {
                        color[i] += a * pixel[i];
                    }
                }
            }
            unsigned char* pixel{out + (size_t(y) * target->width + x) * 4};
            // The weights of a target pixel add up to the number of source pixels.
            pixel[3] = static_cast<unsigned char>((alpha + total / 2) / total);
            for (int i = 0; i < 3; ++i) {
                pixel[i] =
                    alpha == 0 ? 0 : static_cast<unsigned char>((color[i] + alpha / 2) / alpha);
            }
        }
    }
    return result;
}

sol::object decode(LuaEngine& engine, const sol::object& data_object)
{
    // The string of the plugin, not copied: data_object holds it while it is decoded.
    const std::string_view data{string_view_arg(data_object, "The image data")};
    if (data.size() > MAX_ENCODED_SIZE) {
        throw LuaException{"The image data is too large"};
    }
    // What the decoder allocates before it knows the size.
    engine.reserve_memory(GCodeThumbnails::DECODER_HEADER_MEMORY);
    GCodeThumbnails::DecodeLimits limits{
        .max_side   = IMAGE_MAX_SIDE,
        .max_pixels = IMAGE_MAX_PIXELS,
        // The decoded pixels, their copy in the image and the buffers of the decoder.
        .accept_size =
            [&engine](const uint32_t width, const uint32_t height, const uint64_t decoder_bytes)
        {
            try {
                engine.reserve_memory(
                    2 * (sizeof(ImageHeader) + pixel_bytes(width, height)) + decoder_bytes
                );
                return true;
            } catch (const LuaException&) {
                return false;
            }
        },
        .should_stop = [&engine] { return engine.poll() != AbortReason::None; },
    };
    GCodeThumbnails::DecodeResult decoded{GCodeThumbnails::decode_image(data, limits)};
    // Cancelled, the deadline, or the memory limit refused the size.
    engine.throw_if_aborted();
    if (!decoded.image) {
        throw LuaException{fmt::format("image.decode(): {}", decoded.error)};
    }
    return make_lua_image(engine, *decoded.image);
}

std::string encode(
    LuaEngine& engine,
    const sol::object& image_object,
    const sol::object& format_object,
    const sol::object& options
)
{
    lua_State* L{engine.state().lua_state()};
    const ImageHeader* image{image_arg(L, image_object)};
    const std::string format_name{string_arg(format_object, "The format")};
    const std::optional<Domain::GCodeThumbnailsFormat> format{format_from_name(format_name)};
    if (!format) {
        throw LuaException{fmt::format(
            "Unknown image format '{}', expected \"png\", \"jpg\" or \"qoi\"",
            format_name
        )};
    }
    int quality{85};
    if (!is_nil(options)) {
        for (const auto& [key, value] : table_arg(options, "The options")) {
            const std::string name{string_arg(key, "An option name")};
            if (name != "quality" || *format != Domain::GCodeThumbnailsFormat::JPG) {
                throw LuaException{
                    fmt::format("Unknown option '{}' of the format {}", name, format_name)
                };
            }
            const int64_t q{integer_arg(value, "quality")};
            if (q < 1 || q > 100) {
                throw LuaException{"quality must be 1 to 100"};
            }
            quality = int(q);
        }
    }
    // The encoder reads the pixels of the image in place: no Lua code runs meanwhile.
    engine.reserve_memory(
        GCodeThumbnails::encode_memory_bound(image->width, image->height, *format)
    );
    engine.throw_if_aborted();
    std::string encoded;
    try {
        encoded = GCodeThumbnails::
            encode_image(pixels(image), image->width, image->height, *format, quality);
    } catch (const std::exception& e) {
        throw LuaException{fmt::format("image.encode(): {}", e.what())};
    }
    engine.check_output_size(encoded.size(), "image.encode");
    // The string of the result.
    engine.reserve_memory(encoded.size());
    return encoded;
}

template <typename Function>
void set_function(LuaEngine& engine, sol::table& table, const char* name, Function&& function)
{
    table.raw_set(
        name,
        engine.guard(
            sol::make_object(
                sol::state_view{engine.state().lua_state()},
                sol::as_function(std::forward<Function>(function))
            )
        )
    );
}

} // namespace

sol::object make_lua_image(LuaEngine& engine, const Domain::Image& image)
{
    sol::state_view lua{engine.state().lua_state()};
    const bool rgba{image.format() == Domain::PixelFormat::RGBA8};
    if ((!rgba && image.format() != Domain::PixelFormat::RGB8)
        || image.width() < 1
        || image.height() < 1
        || uint32_t(image.width()) > IMAGE_MAX_SIDE
        || uint32_t(image.height()) > IMAGE_MAX_SIDE
        || uint64_t(image.width()) * uint64_t(image.height()) > IMAGE_MAX_PIXELS
        || image.pixels.size() != size_t(image.width()) * size_t(image.height()) * (rgba ? 4 : 3))
    {
        return sol::make_object(lua, sol::lua_nil);
    }
    auto [object, target] = new_image(engine, uint32_t(image.width()), uint32_t(image.height()));
    unsigned char* out{pixels(target)};
    if (rgba) {
        std::memcpy(out, image.pixels.data(), image.pixels.size());
    } else {
        for (size_t i = 0, count = size_t(image.width()) * size_t(image.height()); i < count; ++i) {
            std::memcpy(out + i * 4, image.pixels.data() + i * 3, 3);
            out[i * 4 + 3] = 255;
        }
    }
    return object;
}

void register_image_module(LuaEngine& engine)
{
    sol::state_view lua{engine.state().lua_state()};
    lua_State* L{lua.lua_state()};

    sol::table methods{lua.create_table()};
    methods.raw_set("get", sol::make_object(lua, &image_get));
    methods.raw_set("set", sol::make_object(lua, &image_set));
    set_function(
        engine,
        methods,
        "resize",
        [&engine](const sol::object& self, const sol::object& width, const sol::object& height)
        { return resize(engine, self, width, height); }
    );

    if (lua_checkstack(L, 3) == 0) {
        throw LuaException{"The Lua stack is full"};
    }
    luaL_newmetatable(L, IMAGE_METATABLE);
    lua_pushliteral(L, "Image");
    lua_setfield(L, -2, "__name");
    methods.push(L);
    lua_pushcclosure(L, &image_index, 1);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, &image_newindex);
    lua_setfield(L, -2, "__newindex");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_pop(L, 1);

    sol::table module{lua.create_table()};
    set_function(
        engine,
        module,
        "new",
        [&engine](const sol::object& width, const sol::object& height)
        {
            const int64_t w{integer_arg(width, "The width")};
            const int64_t h{integer_arg(height, "The height")};
            check_size(w, h);
            return new_image(engine, uint32_t(w), uint32_t(h)).first;
        }
    );
    set_function(
        engine,
        module,
        "decode",
        [&engine](const sol::object& data) { return decode(engine, data); }
    );
    set_function(
        engine,
        module,
        "encode",
        [&engine](const sol::object& image, const sol::object& format, const sol::object& options)
        { return encode(engine, image, format, options); }
    );
    engine.globals().raw_set("image", module);
}

} // namespace Slic3r::App::Lua
