#pragma once

#include "Slic3r/Biz/Lua/LuaEngine.hpp"
#include "Slic3r/Domain/Image.hpp"

#include <sol/sol.hpp>

#include <cstddef>
#include <cstdint>

namespace Slic3r::App::Lua {

// The largest number of points a function of `geom` reads or produces in one call.
inline constexpr std::size_t GEOM_MAX_POINTS{std::size_t{1} << 20};
// The largest absolute coordinate, offset and tolerance of `geom` in mm: the points are scaled to
// 32-bit integers (1 nm). An offset whose result could leave this range is an error.
inline constexpr double GEOM_MAX_COORDINATE{1000.};

// The largest width and height of an image.
inline constexpr std::uint32_t IMAGE_MAX_SIDE{8192};
// The largest number of pixels of an image.
inline constexpr std::uint64_t IMAGE_MAX_PIXELS{std::uint64_t{1} << 24};

/**
 * @brief Registers the global `geom` module (spec E06, 7.7) in an engine with the pipeline
 * profile. Native code (inside LuaEngine::run_native()); the functions are guarded.
 *
 * Points are tables `{x = <mm>, y = <mm>}`, polygons and polylines are arrays of points, scaled
 * to integers for the computations. The polygons of an input fill their area by the non-zero rule
 * (spec D26), also for `offset`. The Clipper operations and `resample` compute in integers
 * (and without multiply-add), so their results do not depend on the platform or the number of
 * threads. `arc_fit` (ArcWelder) fits in floating point: a compiler that contracts multiply-add
 * into FMA may change the last bits of a center or a radius and, in a borderline case, where an
 * arc ends.
 */
void register_geom_module(Biz::Lua::LuaEngine& engine);

/**
 * @brief Registers the global `image` module and the image type (spec E06, 7.7) in an engine with
 * the pipeline profile. Native code (inside LuaEngine::run_native()).
 *
 * An image is a userdata whose memory holds its RGBA pixels, so it counts against the memory
 * limit of the engine. `img.width` and `img.height` are fields; `img:get(x, y)` and
 * `img:set(x, y, r, g, b [, a])` use 0-based pixel coordinates from the top-left corner and
 * channels 0..255.
 */
void register_image_module(Biz::Lua::LuaEngine& engine);

/**
 * @brief A new image of the `image` module with the pixels of an RGBA8 or RGB8 image, nil for
 * another pixel format or an image larger than the limits. Native code; the module must be
 * registered.
 */
sol::object make_lua_image(Biz::Lua::LuaEngine& engine, const Domain::Image& image);

} // namespace Slic3r::App::Lua
