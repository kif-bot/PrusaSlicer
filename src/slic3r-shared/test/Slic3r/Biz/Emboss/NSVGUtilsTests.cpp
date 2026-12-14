#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Emboss/NSVGUtils.hpp"
#include "Slic3r/Log.hpp" // used by TestTempDir.hpp
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <nanosvg/nanosvg.h>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <array>
#include <string>
#include <vector>

using Slic3r::Biz::Emboss::NSVGimage_ptr;

namespace {

using Bounds = std::array<float, 4>; // min x, min y, max x, max y

std::vector<Bounds> shape_bounds(const NSVGimage_ptr& image)
{
    REQUIRE(image != nullptr);
    std::vector<Bounds> result;
    for (const NSVGshape* shape = image->shapes; shape != nullptr; shape = shape->next)
        result.push_back({shape->bounds[0], shape->bounds[1], shape->bounds[2], shape->bounds[3]});
    return result;
}

// In pixels at 96 DPI, with the viewBox of svg_document(), the coordinates of the shapes are the
// user units of the document.
std::vector<Bounds> shape_bounds(const std::string& svg)
{
    return shape_bounds(Slic3r::Biz::Emboss::nsvgParse(svg, "px", 96.f));
}

std::string svg_document(const std::string& content)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
           "width=\"100\" height=\"100\" viewBox=\"0 0 100 100\">"
        + content
        + "</svg>";
}

void check_bounds(const Bounds& bounds, const Bounds& expected)
{
    CAPTURE(bounds, expected);
    for (size_t i = 0; i < bounds.size(); ++i)
        CHECK(bounds[i] == Catch::Approx(expected[i]).margin(1e-3));
}

const std::string SQUARE_DEFS = "<defs><rect id=\"square\" width=\"10\" height=\"10\"/></defs>";

} // namespace

// Fork issue #248: nanosvg skips <defs> and has no <use>, Cairo and PDF-to-SVG text draws its
// glyphs from <defs> by <use>.
TEST_CASE("SVG use draws the referenced element at its offset", "[Emboss][SVG]")
{
    const std::string href = GENERATE(std::string{"href"}, std::string{"xlink:href"});
    CAPTURE(href);
    const std::vector<Bounds> shapes = shape_bounds(svg_document(
        SQUARE_DEFS
        + "<use "
        + href
        + "=\"#square\"/><use "
        + href
        + "=\"#square\" x=\"20\" y=\"5\"/>"
    ));
    REQUIRE(shapes.size() == 2);
    check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
    check_bounds(shapes[1], {20.f, 5.f, 30.f, 15.f});
}

TEST_CASE("SVG use applies its transform before its x and y", "[Emboss][SVG]")
{
    // transform × translate(x, y): (0, 0) is moved to (5, 0), then scaled to (10, 0).
    const std::vector<Bounds> shapes = shape_bounds(
        svg_document(SQUARE_DEFS + "<use href=\"#square\" x=\"5\" transform=\"scale(2)\"/>")
    );
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {10.f, 0.f, 30.f, 20.f});
}

TEST_CASE("SVG use passes its presentation attributes to the copy", "[Emboss][SVG]")
{
    const NSVGimage_ptr image = Slic3r::Biz::Emboss::nsvgParse(
        svg_document(SQUARE_DEFS + "<use href=\"#square\" fill=\"none\" stroke=\"black\"/>"),
        "px",
        96.f
    );
    REQUIRE(image != nullptr);
    REQUIRE(image->shapes != nullptr);
    CHECK(image->shapes->fill.type == NSVG_PAINT_NONE);
    CHECK(image->shapes->stroke.type == NSVG_PAINT_COLOR);
}

TEST_CASE("SVG use of a group with uses draws all of them", "[Emboss][SVG]")
{
    const std::vector<Bounds> shapes =
        shape_bounds(svg_document(
            SQUARE_DEFS
            + "<defs><g id=\"pair\"><use href=\"#square\"/><use href=\"#square\" x=\"20\"/></g></defs>"
              "<use xlink:href=\"#pair\" y=\"30\"/>"
        ));
    REQUIRE(shapes.size() == 2);
    check_bounds(shapes[0], {0.f, 30.f, 10.f, 40.f});
    check_bounds(shapes[1], {20.f, 30.f, 30.f, 40.f});
}

TEST_CASE("SVG use of a symbol draws its content as a group", "[Emboss][SVG]")
{
    // The viewBox of a symbol is not applied.
    const std::vector<Bounds> shapes = shape_bounds(svg_document(
        "<defs><symbol id=\"mark\" viewBox=\"0 0 1 1\"><rect width=\"10\" height=\"10\"/></symbol></defs>"
        "<use href=\"#mark\" x=\"7\" y=\"3\"/>"
    ));
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {7.f, 3.f, 17.f, 13.f});
}

TEST_CASE("SVG use which refers to itself terminates", "[Emboss][SVG]")
{
    SECTION("a use of itself and of its parent")
    {
        // Only the rectangle of the group is drawn.
        const std::vector<Bounds> shapes = shape_bounds(svg_document(
            "<g id=\"loop\"><rect width=\"10\" height=\"10\"/><use href=\"#loop\" x=\"50\"/></g>"
            "<use id=\"self\" href=\"#self\" x=\"5\"/>"
        ));
        REQUIRE(shapes.size() == 1);
        check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
    }
    SECTION("two definitions using each other")
    {
        const std::vector<Bounds> shapes = shape_bounds(svg_document(
            "<defs><g id=\"a\"><use href=\"#b\"/></g>"
            "<g id=\"b\"><rect width=\"10\" height=\"10\"/><use href=\"#a\" x=\"50\"/></g></defs>"
            "<use href=\"#a\" y=\"20\"/>"
        ));
        REQUIRE(shapes.size() == 1);
        check_bounds(shapes[0], {0.f, 20.f, 10.f, 30.f});
    }
}

TEST_CASE("SVG use of a missing element is ignored", "[Emboss][SVG]")
{
    const std::vector<Bounds> shapes = shape_bounds(svg_document(
        "<rect width=\"10\" height=\"10\"/><use href=\"#missing\" x=\"20\"/><use href=\"other.svg#a\"/>"
    ));
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
}

TEST_CASE("SVG file with uses is read with them drawn", "[Emboss][SVG]")
{
    const Tests::TestTempDir temp_dir;
    const boost::filesystem::path path = temp_dir.path() / "uses.svg";
    {
        boost::nowide::ofstream file{path.string(), std::ios::binary};
        file << svg_document(
            SQUARE_DEFS + "<use href=\"#square\"/><use href=\"#square\" x=\"20\"/>"
        );
    }
    const std::vector<Bounds> shapes =
        shape_bounds(Slic3r::Biz::Emboss::nsvgParseFromFile(path.string(), "px", 96.f));
    REQUIRE(shapes.size() == 2);
    check_bounds(shapes[1], {20.f, 0.f, 30.f, 10.f});
}
