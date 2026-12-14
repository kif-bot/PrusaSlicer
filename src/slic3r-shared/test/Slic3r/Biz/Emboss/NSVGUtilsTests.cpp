#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Emboss/NSVGUtils.hpp"
#include "Slic3r/Log.hpp" // used by TestTempDir.hpp
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <nanosvg/nanosvg.h>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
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

// Review of #248: a symbol is drawn only by a use, nanosvg draws one outside <defs> in place.
TEST_CASE("SVG symbol outside defs is drawn only by its use", "[Emboss][SVG]")
{
    const std::vector<Bounds> shapes = shape_bounds(svg_document(
        "<symbol id=\"mark\"><rect width=\"10\" height=\"10\"/></symbol>"
        "<use href=\"#mark\" x=\"50\"/>"
    ));
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {50.f, 0.f, 60.f, 10.f});
}

TEST_CASE("SVG use before the element it refers to draws it", "[Emboss][SVG]")
{
    const std::vector<Bounds> shapes =
        shape_bounds(svg_document("<use href=\"#square\" x=\"20\"/>" + SQUARE_DEFS));
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {20.f, 0.f, 30.f, 10.f});
}

TEST_CASE("SVG attribute of the referenced element wins over the use", "[Emboss][SVG]")
{
    // nanosvg stores a colour as 0xAABBGGRR.
    const NSVGimage_ptr image = Slic3r::Biz::Emboss::nsvgParse(
        svg_document(
            "<defs><rect id=\"red\" width=\"10\" height=\"10\" fill=\"#ff0000\"/></defs>"
            "<use href=\"#red\" fill=\"#0000ff\" style=\"fill:#0000ff\"/>"
        ),
        "px",
        96.f
    );
    REQUIRE(image != nullptr);
    REQUIRE(image->shapes != nullptr);
    REQUIRE(image->shapes->fill.type == NSVG_PAINT_COLOR);
    CHECK((image->shapes->fill.color & 0xFFFFFFu) == 0x0000FFu);
}

TEST_CASE("SVG use x and y are read with their unit", "[Emboss][SVG]")
{
    // At 96 DPI 0.25 in are 24 px. A value which is not a number with an absolute unit is
    // ignored.
    const std::string x = GENERATE(
        std::string{"0.25in"},
        std::string{" 24px "},
        std::string{"+24"},
        std::string{"18pt"},
        std::string{"nan"},
        std::string{"inf"},
        std::string{"5%"},
        std::string{"abc"}
    );
    CAPTURE(x);
    const bool valid                 = x != "nan" && x != "inf" && x != "5%" && x != "abc";
    const std::vector<Bounds> shapes = shape_bounds(
        svg_document(SQUARE_DEFS + "<use href=\"#square\" x=\"" + x + "\" y=\"10px\"/>")
    );
    REQUIRE(shapes.size() == 1);
    const float left = valid ? 24.f : 0.f;
    check_bounds(shapes[0], {left, 10.f, left + 10.f, 20.f});
}

TEST_CASE("SVG use of a nested svg is ignored", "[Emboss][SVG]")
{
    const std::string svg = svg_document(
        "<defs><svg id=\"inner\" width=\"10\" height=\"10\" viewBox=\"0 0 1 1\">"
        "<rect width=\"1\" height=\"1\"/></svg></defs>"
        "<rect width=\"10\" height=\"10\"/><use href=\"#inner\" x=\"30\"/>"
    );
    CHECK_FALSE(Slic3r::Biz::Emboss::expand_uses(svg).has_value());
    const NSVGimage_ptr image = Slic3r::Biz::Emboss::nsvgParse(svg, "px", 96.f);
    REQUIRE(image != nullptr);
    CHECK(image->width == Catch::Approx(100.f));
    const std::vector<Bounds> shapes = shape_bounds(image);
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
}

// Review of #248: nanosvg draws the shapes of a clip path, mask, pattern or marker as ordinary
// shapes, so an expanded use in them would add the clip region (Adobe Illustrator writes
// <clipPath><use xlink:href="#SVGID_1_"/></clipPath>) to the image.
TEST_CASE("SVG use in a clip path, mask, pattern or marker is not expanded", "[Emboss][SVG]")
{
    const std::string container = GENERATE(
        std::string{"clipPath"}, std::string{"mask"}, std::string{"pattern"}, std::string{"marker"}
    );
    CAPTURE(container);
    const std::string unsupported = "<" + container + " id=\"c\"><use xlink:href=\"#square\" "
                                    "style=\"overflow:visible;\"/></" + container + ">";
    const std::string path = "<path d=\"M60 60h20v20h-20z\"/>";

    // Only the use in the container: the document is passed to nanosvg as it is.
    const std::string only = svg_document(SQUARE_DEFS + unsupported + path);
    CHECK_FALSE(Slic3r::Biz::Emboss::expand_uses(only).has_value());
    std::vector<Bounds> shapes = shape_bounds(only);
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {60.f, 60.f, 80.f, 80.f});

    // A visible use is expanded, the use in the container is not, also in a copied group.
    const std::string svg = svg_document(
        SQUARE_DEFS + "<defs><g id=\"group\">" + unsupported + path + "</g></defs>"
        + "<use href=\"#group\"/><use href=\"#square\" x=\"30\"/>"
    );
    CHECK(Slic3r::Biz::Emboss::expand_uses(svg).has_value());
    shapes = shape_bounds(svg);
    REQUIRE(shapes.size() == 2);
    check_bounds(shapes[0], {60.f, 60.f, 80.f, 80.f});
    check_bounds(shapes[1], {30.f, 0.f, 40.f, 10.f});

    // A use of the container itself draws nothing, as in a browser.
    const std::string of_container = svg_document(
        "<defs><" + container + " id=\"c\"><rect width=\"50\" height=\"50\"/></" + container
        + "></defs>" + path + "<use href=\"#c\"/>"
    );
    CHECK_FALSE(Slic3r::Biz::Emboss::expand_uses(of_container).has_value());
    shapes = shape_bounds(of_container);
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {60.f, 60.f, 80.f, 80.f});
}

TEST_CASE("SVG without a use that can be expanded is parsed unchanged", "[Emboss][SVG]")
{
    const std::string content = GENERATE(
        std::string{"<!-- <use href=\"#square\"/> --><rect width=\"10\" height=\"10\"/>"},
        std::string{
            "<metadata><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
            "<rdf:user>a</rdf:user></rdf:RDF></metadata><rect width=\"10\" height=\"10\"/>"
        },
        std::string{"<rect width=\"10\" height=\"10\"/><use href=\"#missing\"/>"},
        std::string{"<rect id=\"a\" width=\"10\" height=\"10\"/><use href=\"#a\" x=\"5\"/></g>"}
    );
    CAPTURE(content);
    const std::string svg = svg_document(content);
    // Nothing is expanded, so nanosvg gets the bytes of the document.
    CHECK_FALSE(Slic3r::Biz::Emboss::expand_uses(svg).has_value());
    const std::vector<Bounds> shapes = shape_bounds(svg);
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
}

TEST_CASE("SVG uses which copy too much are not expanded", "[Emboss][SVG]")
{
    std::string content{"<rect width=\"10\" height=\"10\"/>"};
    SECTION("uses multiplying each other")
    {
        // 10^10 copies of the rectangle.
        content += "<defs><rect id=\"g0\" width=\"1\" height=\"1\"/>";
        for (int level = 1; level <= 10; ++level) {
            content += "<g id=\"g" + std::to_string(level) + "\">";
            for (int i = 0; i < 10; ++i)
                content += "<use href=\"#g" + std::to_string(level - 1) + "\"/>";
            content += "</g>";
        }
        content += "</defs><use href=\"#g10\"/>";
    }
    SECTION("a large element used many times")
    {
        // 40 copies of 1 MB.
        content += "<defs><rect id=\"big\" width=\"1\" height=\"1\" data-blob=\""
            + std::string(1024 * 1024, 'x')
            + "\"/></defs>";
        for (int i = 0; i < 40; ++i)
            content += "<use href=\"#big\"/>";
    }
    const std::string svg = svg_document(content);
    CHECK_FALSE(Slic3r::Biz::Emboss::expand_uses(svg).has_value());
    // Parsed as it is: only the rectangle outside <defs>.
    const std::vector<Bounds> shapes = shape_bounds(svg);
    REQUIRE(shapes.size() == 1);
    check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
}

TEST_CASE("SVG chains of uses longer than the nesting limit terminate", "[Emboss][SVG]")
{
    // A chain of 100 groups, each using the previous one, the first one has the rectangle.
    // Defined in document order, each use is expanded before the next group copies it, so the
    // rectangle is drawn. Defined in reverse order, the copies nest deeper than the limit, the
    // expansion stops there.
    const bool reverse = GENERATE(false, true);
    CAPTURE(reverse);
    constexpr int chain = 100;
    std::vector<std::string> groups{"<g id=\"c0\"><rect width=\"10\" height=\"10\"/></g>"};
    for (int i = 1; i <= chain; ++i)
        groups.push_back(
            "<g id=\"c"
            + std::to_string(i)
            + "\"><use href=\"#c"
            + std::to_string(i - 1)
            + "\"/></g>"
        );
    if (reverse)
        std::reverse(groups.begin(), groups.end());
    std::string content = "<defs>";
    for (const std::string& group : groups)
        content += group;
    content += "</defs><use href=\"#c" + std::to_string(chain) + "\"/>";
    const std::string svg = svg_document(content);

    CHECK(Slic3r::Biz::Emboss::expand_uses(svg).has_value());
    const NSVGimage_ptr image = Slic3r::Biz::Emboss::nsvgParse(svg, "px", 96.f);
    REQUIRE(image != nullptr);
    if (!reverse) {
        const std::vector<Bounds> shapes = shape_bounds(image);
        REQUIRE(shapes.size() == 1);
        check_bounds(shapes[0], {0.f, 0.f, 10.f, 10.f});
    }
}

TEST_CASE("SVG file which can not be read gives no image", "[Emboss][SVG]")
{
    const Tests::TestTempDir temp_dir;
    const std::string path = GENERATE(std::string{"missing.svg"}, std::string{"folder.svg"});
    CAPTURE(path);
    boost::filesystem::create_directory(temp_dir.path() / "folder.svg");
    CHECK(
        Slic3r::Biz::Emboss::nsvgParseFromFile((temp_dir.path() / path).string(), "px", 96.f)
        == nullptr
    );
}
