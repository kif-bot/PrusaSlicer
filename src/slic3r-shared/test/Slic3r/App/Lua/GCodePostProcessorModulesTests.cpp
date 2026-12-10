#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "GCodePostProcessorTestUtils.hpp"

#include "Slic3r/Domain/Image.hpp"

#include <string>

using namespace Slic3r;
using namespace Slic3r::Test::PostProcessors;
using Catch::Matchers::ContainsSubstring;

namespace {

// The result of a Lua function body run in process(), converted with tostring().
std::string eval(const std::string& body, const Input& input = {})
{
    return written("(function() " + body + " end)()", input);
}

// The error a Lua function body raises, caught by pcall in process().
std::string eval_error(const std::string& body)
{
    return written("select(2, pcall(function() " + body + " end))");
}

// Lua code of a function `fmt(points)` formatting a list of points as "x,y x,y".
const std::string FORMAT_POINTS{
    "local function fmt(points)\n"
    "  local out = {}\n"
    "  for i, p in ipairs(points) do out[i] = string.format('%g,%g', p.x, p.y) end\n"
    "  return table.concat(out, ' ')\n"
    "end\n"
};

const std::string SQUARES{
    "local a = {{x = 0, y = 0}, {x = 10, y = 0}, {x = 10, y = 10}, {x = 0, y = 10}}\n"
    "local b = {{x = 5, y = 5}, {x = 15, y = 5}, {x = 15, y = 15}, {x = 5, y = 15}}\n"
    "local function box(polygons)\n"
    "  local all = {}\n"
    "  for _, polygon in ipairs(polygons) do\n"
    "    for _, p in ipairs(polygon) do all[#all + 1] = p end\n"
    "  end\n"
    "  local b = geom.bbox(all)\n"
    "  return string.format('%d %g,%g %g,%g', #polygons, b.min.x, b.min.y, b.max.x, b.max.y)\n"
    "end\n"
};

} // namespace

// ---- geom -------------------------------------------------------------------------------------

TEST_CASE("geom.bbox() and geom.convex_hull()", "[PostProcessor]")
{
    CHECK(
        eval(
            "local b = geom.bbox({{x = 1, y = 2}, {x = -3.5, y = 5}, {x = 0, y = 0}})\n"
            "return string.format('%g,%g %g,%g', b.min.x, b.min.y, b.max.x, b.max.y)"
        )
        == "-3.5,0 1,5"
    );
    CHECK(eval("return geom.bbox({})") == "nil");
    // The inner point is not on the hull.
    CHECK(
        eval(
            FORMAT_POINTS
            + "return #geom.convex_hull({{x = 0, y = 0}, {x = 4, y = 0}, {x = 2, y = 1},"
              " {x = 4, y = 4}, {x = 0, y = 4}})"
        )
        == "4"
    );
}

TEST_CASE("geom.offset(), geom.union(), geom.intersection() and geom.diff()", "[PostProcessor]")
{
    CHECK(eval(SQUARES + "return box(geom.offset({a}, 1))") == "1 -1,-1 11,11");
    CHECK(eval(SQUARES + "return box(geom.offset({a}, -2))") == "1 2,2 8,8");
    CHECK(eval(SQUARES + "return #geom.offset({a}, -6)") == "0");
    CHECK(eval(SQUARES + "return box(geom.union({a}, {b}))") == "1 0,0 15,15");
    CHECK(eval(SQUARES + "return box(geom.union({a, b}))") == "1 0,0 15,15");
    CHECK(eval(SQUARES + "return box(geom.intersection({a}, {b}))") == "1 5,5 10,10");
    CHECK(eval(SQUARES + "return box(geom.diff({a}, {b}))") == "1 0,0 10,10");
    CHECK(eval(SQUARES + "return #geom.diff({a}, {a})") == "0");
}

TEST_CASE("geom.offset() fills its input by the non-zero rule", "[PostProcessor]")
{
    const std::string shapes{
        SQUARES
        + "local cw = {{x = 0, y = 0}, {x = 0, y = 10}, {x = 10, y = 10}, {x = 10, y = 0}}\n"
          "local right = {{x = 10, y = 0}, {x = 20, y = 0}, {x = 20, y = 10}, {x = 10, y = 10}}\n"
          "local outer = {{x = 0, y = 0}, {x = 20, y = 0}, {x = 20, y = 20}, {x = 0, y = 20}}\n"
          "local hole = {{x = 5, y = 5}, {x = 5, y = 15}, {x = 15, y = 15}, {x = 15, y = 5}}\n"
          "local b_cw = {b[4], b[3], b[2], b[1]}\n"
    };
    // A clockwise ring fills the same area as a counterclockwise one.
    CHECK(eval(shapes + "return box(geom.offset({cw}, 1))") == "1 -1,-1 11,11");
    CHECK(eval(shapes + "return box(geom.offset({cw}, -1))") == "1 1,1 9,9");
    // Rings sharing an edge or overlapping are one area.
    CHECK(eval(shapes + "return box(geom.offset({a, right}, -1))") == "1 1,1 19,9");
    CHECK(eval(shapes + "return box(geom.offset({a, b}, -1))") == "1 1,1 14,14");
    // A hole grows inward.
    CHECK(
        eval(
            shapes
            + "local r = geom.offset({outer, hole}, 1)\n"
              "return box(r) .. ' ' .. box({r[1]}) .. ' ' .. box({r[2]})"
        )
        == "2 -1,-1 21,21 1 -1,-1 21,21 1 6,6 14,14"
    );
    // Rings of opposite orientations cancel where they overlap, as in geom.union().
    CHECK(
        eval(shapes + "return box(geom.offset({a, b_cw}, 0))")
        == eval(shapes + "return box(geom.union({a, b_cw}))")
    );
    // Without an offset, the area of the input.
    CHECK(eval(shapes + "return box(geom.offset({cw}, 0))") == "1 0,0 10,10");
    CHECK(eval(shapes + "return box(geom.offset({a, b}, 0))") == "1 0,0 15,15");
    CHECK(eval(shapes + "return #geom.offset({}, 0)") == "0");
}

TEST_CASE("geom.offset() keeps its result in the coordinate range", "[PostProcessor]")
{
    // The miter of the sharp corner could reach beyond the integer range of Clipper.
    CHECK_THAT(
        eval_error("geom.offset({{{x = 900, y = 0}, {x = 1000, y = 0}, {x = 900, y = 100}}}, 600)"),
        ContainsSubstring("could leave the coordinate range of 1000 mm")
    );
    CHECK_THAT(
        eval_error(
            "geom.offset({{{x = 990, y = 0}, {x = 1000, y = 0}, {x = 1000, y = 10}, {x = 990, y = 10}}}, 5)"
        ),
        ContainsSubstring("leaves the coordinate range of 1000 mm")
    );
    // A negative offset grows the holes: the miter of the hole's corner at x = 999 could leave the
    // range (it returned a wrong area without an error).
    CHECK_THAT(
        eval_error(
            "local outer = {{x = -1000, y = -1000}, {x = 1000, y = -1000}, {x = 1000, y = 1000},"
            " {x = -1000, y = 1000}}\n"
            "local hole = {{x = 940, y = -30}, {x = 940, y = 30}, {x = 999, y = 0}}\n"
            "geom.offset({outer, hole}, -900)"
        ),
        ContainsSubstring("could leave the coordinate range of 1000 mm")
    );
    // Shrinking an area without holes keeps its miters inside it.
    CHECK(
        eval(
            SQUARES
            + "local big = {{x = -1000, y = -1000}, {x = 1000, y = -1000}, {x = 1000, y = 1000},"
              " {x = -1000, y = 1000}}\n"
              "return box(geom.offset({big}, -400))"
        )
        == "1 -600,-600 600,600"
    );
    // The same shape with a hole at a tenth of the size is computed: the hole grows to the edge.
    CHECK(
        eval(
            SQUARES
            + "local outer = {{x = -100, y = -100}, {x = 100, y = -100}, {x = 100, y = 100},"
              " {x = -100, y = 100}}\n"
              "local hole = {{x = 94, y = -3}, {x = 94, y = 3}, {x = 99.9, y = 0}}\n"
              "return box(geom.offset({outer, hole}, -90))"
        )
        == "1 -10,-10 4,10"
    );
    // A large offset of a small polygon near the origin is fine.
    CHECK(eval(SQUARES + "return box(geom.offset({a}, 300))") == "1 -300,-300 310,310");
}

TEST_CASE("geom.resample()", "[PostProcessor]")
{
    CHECK(
        eval(FORMAT_POINTS + "return fmt(geom.resample({{x = 0, y = 0}, {x = 10, y = 0}}, 2.5))")
        == "0,0 2.5,0 5,0 7.5,0 10,0"
    );
    // The distance is measured along the polyline, the last point is kept.
    CHECK(
        eval(
            FORMAT_POINTS
            + "return fmt(geom.resample({{x = 0, y = 0}, {x = 3, y = 0}, {x = 3, y = 3}}, 2))"
        )
        == "0,0 2,0 3,1 3,3"
    );
    CHECK(eval(FORMAT_POINTS + "return fmt(geom.resample({{x = 1, y = 1}}, 1))") == "1,1");
}

TEST_CASE("geom.arc_fit()", "[PostProcessor]")
{
    // A quarter circle of radius 10 around (20, 20), counterclockwise.
    const std::string quarter{
        "local points = {}\n"
        "for i = 0, 64 do\n"
        "  local a = math.pi / 2 * i / 64\n"
        "  points[#points + 1] = {x = 20 + 10 * math.cos(a), y = 20 + 10 * math.sin(a)}\n"
        "end\n"
    };
    CHECK(
        eval(
            quarter
            + "local s = geom.arc_fit(points, 0.01)\n"
              "local arc = s[1]\n"
              "return string.format('%d %s %.2f %.2f,%.2f %s %.2f,%.2f %.2f,%.2f', #s, arc.type,"
              " arc.radius, arc.center.x, arc.center.y, tostring(arc.ccw), arc.from.x, arc.from.y,"
              " s[#s].to.x, s[#s].to.y)"
        )
        == "1 arc 10.00 20.00,20.00 true 30.00,20.00 20.00,30.00"
    );
    CHECK(
        eval(
            "local s = geom.arc_fit({{x = 0, y = 0}, {x = 5, y = 0}, {x = 5, y = 5}}, 0.01)\n"
            "return #s .. ' ' .. s[1].type .. ' ' .. s[2].type .. ' ' .. tostring(s[1].radius)"
        )
        == "2 line line nil"
    );
    // Long inputs are fitted in pieces which share their ends: the segments stay connected.
    CHECK(
        eval(
            "local points = {}\n"
            "for i = 0, 10000 do points[#points + 1] = {x = i * 0.01, y = (i % 2) * 0.5} end\n"
            "local s = geom.arc_fit(points, 0.01)\n"
            "for i = 2, #s do\n"
            "  if s[i].from.x ~= s[i - 1].to.x or s[i].from.y ~= s[i - 1].to.y then return 'gap' end\n"
            "end\n"
            "return #s"
        )
        == "10000"
    );
}

TEST_CASE("geom checks its arguments", "[PostProcessor]")
{
    CHECK_THAT(eval_error("geom.bbox('points')"), ContainsSubstring("The points must be a table"));
    CHECK_THAT(eval_error("geom.bbox({{x = 1}})"), ContainsSubstring("The coordinate y"));
    CHECK_THAT(eval_error("geom.bbox({{x = '1', y = 2}})"), ContainsSubstring("The coordinate x"));
    CHECK_THAT(
        eval_error("geom.bbox({{x = 0/0, y = 2}})"),
        ContainsSubstring("from -1000 to 1000")
    );
    CHECK_THAT(
        eval_error("geom.bbox({{x = 1001, y = 2}})"),
        ContainsSubstring("from -1000 to 1000")
    );
    CHECK_THAT(
        eval_error("geom.offset({{{x = 0, y = 0}, {x = 1, y = 0}}}, 1)"),
        ContainsSubstring("fewer than 3 points")
    );
    CHECK_THAT(
        eval_error("geom.offset({{{x = 0, y = 0}, {x = 1, y = 0}, {x = 1, y = 1}}}, 1/0)"),
        ContainsSubstring("The offset must be")
    );
    CHECK_THAT(
        eval_error("geom.resample({{x = 0, y = 0}, {x = 1, y = 0}}, 0)"),
        ContainsSubstring("greater than 0")
    );
    CHECK_THAT(
        eval_error("geom.arc_fit({{x = 0, y = 0}, {x = 1, y = 0}}, -1)"),
        ContainsSubstring("greater than 0")
    );
    // Metamethods of the plugin's tables are not called.
    CHECK_THAT(
        eval_error("geom.bbox({setmetatable({}, {__index = function() return 1 end})})"),
        ContainsSubstring("The coordinate x")
    );
    CHECK_THAT(
        eval_error(
            "local p = {x = 0, y = 0}\nlocal points = {}\n"
            "for i = 1, (1 << 20) + 1 do points[i] = p end\n"
            "geom.bbox(points)"
        ),
        ContainsSubstring("more than 1048576 points")
    );
}

// ---- image ------------------------------------------------------------------------------------

TEST_CASE("image.new(), img:get() and img:set()", "[PostProcessor]")
{
    CHECK(eval("local img = image.new(3, 2)\nreturn img.width .. 'x' .. img.height") == "3x2");
    CHECK(eval("return table.concat({image.new(3, 2):get(2, 1)}, ',')") == "0,0,0,0");
    CHECK(
        eval(
            "local img = image.new(3, 2)\nimg:set(2, 1, 10, 20, 30, 40)\nimg:set(0, 0, 1, 2, 3)\n"
            "return table.concat({img:get(2, 1)}, ',') .. ' ' .. table.concat({img:get(0, 0)}, ',')"
            " .. ' ' .. table.concat({img:get(1, 1)}, ',')"
        )
        == "10,20,30,40 1,2,3,255 0,0,0,0"
    );
    CHECK(eval("return type(image.new(1, 1))") == "userdata");
    // The sandbox does not hand out the metatable of a userdata.
    CHECK_THAT(
        eval_error("getmetatable(image.new(1, 1))"),
        ContainsSubstring("Invalid metadata target")
    );
}

TEST_CASE("image checks its arguments", "[PostProcessor]")
{
    CHECK_THAT(eval_error("image.new(0, 5)"), ContainsSubstring("The image size 0 x 5 is invalid"));
    CHECK_THAT(eval_error("image.new(8193, 1)"), ContainsSubstring("is invalid"));
    CHECK_THAT(eval_error("image.new(8192, 4096)"), ContainsSubstring("is invalid"));
    CHECK_THAT(eval_error("image.new(1.5, 1)"), ContainsSubstring("must be an integer"));
    CHECK_THAT(eval_error("image.new(1, 1):get(1, 0)"), ContainsSubstring("outside of the image"));
    CHECK_THAT(eval_error("image.new(1, 1):get(0, -1)"), ContainsSubstring("outside of the image"));
    CHECK_THAT(eval_error("image.new(1, 1):get('0', 0)"), ContainsSubstring("x must be a number"));
    CHECK_THAT(
        eval_error("image.new(1, 1):set(0, 0, 256, 0, 0)"),
        ContainsSubstring("r must be 0 to 255")
    );
    CHECK_THAT(
        eval_error("image.new(1, 1):set(0, 0, 0, 0, 0, -1)"),
        ContainsSubstring("a must be 0 to 255")
    );
    CHECK_THAT(
        eval_error("image.new(1, 1):set(0, 0, 0, 0)"),
        ContainsSubstring("b must be a number")
    );
    CHECK_THAT(eval_error("image.new(1, 1).width = 5"), ContainsSubstring("cannot be changed"));
    CHECK_THAT(eval_error("image.new(1, 1).get({}, 0, 0)"), ContainsSubstring("Expected an image"));
    CHECK_THAT(eval_error("image.encode({}, 'png')"), ContainsSubstring("Expected an image"));
    CHECK_THAT(
        eval_error("image.encode(image.new(1, 1), 'bmp')"),
        ContainsSubstring("Unknown image format 'bmp'")
    );
    CHECK_THAT(
        eval_error("image.encode(image.new(1, 1), 'png', {quality = 50})"),
        ContainsSubstring("Unknown option 'quality'")
    );
    CHECK_THAT(
        eval_error("image.encode(image.new(1, 1), 'jpg', {quality = 0})"),
        ContainsSubstring("quality must be 1 to 100")
    );
}

TEST_CASE("image.encode() and image.decode()", "[PostProcessor]")
{
    const std::string make{
        "local img = image.new(5, 4)\n"
        "for y = 0, 3 do for x = 0, 4 do img:set(x, y, x * 50, y * 60, 7, 255 - x) end end\n"
        "local function same(a, b)\n"
        "  if a.width ~= b.width or a.height ~= b.height then return false end\n"
        "  for y = 0, a.height - 1 do for x = 0, a.width - 1 do\n"
        "    local r1, g1, b1, a1 = a:get(x, y)\n"
        "    local r2, g2, b2, a2 = b:get(x, y)\n"
        "    if r1 ~= r2 or g1 ~= g2 or b1 ~= b2 or a1 ~= a2 then return false end\n"
        "  end end\n"
        "  return true\n"
        "end\n"
    };
    CHECK(eval(make + "return same(img, image.decode(image.encode(img, 'png')))") == "true");
    CHECK(eval(make + "return same(img, image.decode(image.encode(img, 'qoi')))") == "true");
    CHECK(eval(make + "return image.encode(img, 'png'):sub(2, 4)") == "PNG");
    CHECK(eval(make + "return image.encode(img, 'qoi'):sub(1, 4)") == "qoif");
    CHECK(
        eval(
            make
            + "local jpg = image.decode(image.encode(img, 'jpg', {quality = 95}))\n"
              "return jpg.width .. 'x' .. jpg.height .. ' ' .. select(4, jpg:get(0, 0))"
        )
        == "5x4 255"
    );
    CHECK(eval(make + "return image.encode(img, 'png') == image.encode(img, 'png')") == "true");
    CHECK_THAT(
        eval_error("image.decode('not an image')"),
        ContainsSubstring("image.decode(): Unknown image format")
    );
    CHECK_THAT(
        eval_error(
            make + "local png = image.encode(img, 'png')\nimage.decode(png:sub(1, #png - 20))"
        ),
        ContainsSubstring("image.decode(): Invalid PNG data")
    );
    CHECK_THAT(eval_error("image.decode(42)"), ContainsSubstring("must be a string"));
}

TEST_CASE("img:resize()", "[PostProcessor]")
{
    // A 2 x 2 block of each color is averaged into one pixel.
    CHECK(
        eval(
            "local img = image.new(4, 2)\n"
            "img:set(0, 0, 100, 0, 0) img:set(1, 0, 200, 0, 0) img:set(0, 1, 0, 0, 0) img:set(1, 1, 100, 0, 0)\n"
            "local small = img:resize(2, 1)\n"
            "return small.width .. 'x' .. small.height .. ' ' .. table.concat({small:get(0, 0)}, ',')"
            " .. ' ' .. table.concat({small:get(1, 0)}, ',') .. ' ' .. img.width"
        )
        == "2x1 100,0,0,255 0,0,0,0 4"
    );
    // A transparent pixel does not darken its opaque neighbor.
    CHECK(
        eval(
            "local img = image.new(2, 1)\nimg:set(0, 0, 200, 100, 50, 255)\n"
            "return table.concat({img:resize(1, 1):get(0, 0)}, ',')"
        )
        == "200,100,50,128"
    );
    // Enlarging repeats the pixels.
    CHECK(
        eval(
            "local img = image.new(1, 1)\nimg:set(0, 0, 9, 8, 7, 6)\n"
            "local big = img:resize(3, 2)\n"
            "return table.concat({big:get(2, 1)}, ',')"
        )
        == "9,8,7,6"
    );
    CHECK_THAT(eval_error("image.new(2, 2):resize(0, 1)"), ContainsSubstring("is invalid"));
}

TEST_CASE("The images are charged to the memory limit", "[PostProcessor]")
{
    const Input input;
    GCodePostProcessorLimits limits;
    limits.memory_limit = 32 * GCodePostProcessorLimits::MIB;
    SECTION("image.new()")
    {
        // 8192 x 2048 RGBA pixels are 64 MiB; pcall cannot catch the abort.
        const ScriptPlugin plugin{"pcall(image.new, 8192, 2048)"};
        CHECK_THAT(
            run_error(plugin.plan, input, limits).message,
            ContainsSubstring("more memory than the limit of 32 MiB")
        );
    }
    SECTION("img:resize()")
    {
        const ScriptPlugin plugin{"pcall(image.new(10, 10).resize, image.new(10, 10), 8192, 2048)"};
        CHECK_THAT(
            run_error(plugin.plan, input, limits).message,
            ContainsSubstring("more memory than the limit of 32 MiB")
        );
    }
    SECTION("image.decode()")
    {
        // The pixels of a QOI image of 4096 x 4096 pixels, all of one color, are 64 MiB.
        const ScriptPlugin plugin{
            "local runs = string.rep(string.char(0xfd), 4096 * 4096 // 62 + 1)\n"
            "local qoi = 'qoif' .. string.pack('>I4I4BB', 4096, 4096, 4, 0) .. runs"
            " .. string.rep('\\0', 7) .. '\\1'\n"
            "pcall(image.decode, qoi)"
        };
        CHECK_THAT(
            run_error(plugin.plan, input, limits).message,
            ContainsSubstring("more memory than the limit of 32 MiB")
        );
    }
}

TEST_CASE("image.encode() is charged with the buffers of its encoder", "[PostProcessor]")
{
    const Input input;
    GCodePostProcessorLimits limits;
    limits.memory_limit = 48 * GCodePostProcessorLimits::MIB;
    // 16 MiB of pixels fit; the PNG encoder may hold four times as much.
    const ScriptPlugin plugin{"local img = image.new(2048, 2048)\npcall(image.encode, img, 'png')"};
    CHECK_THAT(
        run_error(plugin.plan, input, limits).message,
        ContainsSubstring("more memory than the limit of 48 MiB")
    );
    // A small image is encoded.
    const ScriptPlugin small{
        "assert(#image.encode(image.new(64, 64), 'png') > 0)\nctx.output:keep_range(1, gcode:count())"
    };
    run(small.plan, input, limits);
}

TEST_CASE("Garbage does not count against the memory of the images", "[PostProcessor]")
{
    const Input input;
    GCodePostProcessorLimits limits;
    limits.memory_limit = 96 * GCodePostProcessorLimits::MIB;
    // 40 MiB stay alive, 40 images of 12 MiB are dropped one after the other.
    const ScriptPlugin plugin{
        "local keep = string.rep('x', 40 << 20)\n"
        "for i = 1, 40 do local img = image.new(2048, 1536) end\n"
        "assert(#keep == 40 << 20)\n"
        "ctx.output:keep_range(1, gcode:count())"
    };
    run(plugin.plan, input, limits);
}

TEST_CASE("The images of ctx.thumbnails()", "[PostProcessor]")
{
    Input input;
    Domain::Image rgba{Domain::PixelFormat::RGBA8, 4, 3};
    rgba.pixels[0] = 10;
    rgba.pixels[1] = 20;
    rgba.pixels[2] = 30;
    rgba.pixels[3] = 40;
    input.thumbnails.push_back({std::move(rgba), true});
    Domain::Image rgb{Domain::PixelFormat::RGB8, 2, 2};
    rgb.pixels[3] = 99;
    input.thumbnails.push_back({std::move(rgb), false});
    CHECK(
        eval(
            "local t = ctx.thumbnails()\n"
            "local a, b = t[1].image, t[2].image\n"
            "return a.width .. 'x' .. a.height .. ' ' .. table.concat({a:get(0, 0)}, ',')"
            " .. ' ' .. table.concat({b:get(1, 0)}, ',')",
            input
        )
        == "4x3 10,20,30,40 99,0,0,255"
    );
    // Each call returns new images, a change does not affect the thumbnails.
    CHECK(
        eval(
            "ctx.thumbnails()[1].image:set(0, 0, 1, 1, 1, 1)\n"
            "return (ctx.thumbnails()[1].image:get(0, 0))",
            input
        )
        == "10"
    );
}
