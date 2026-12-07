#include <unordered_map>
#include <random>
#include <numeric>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sla_test_utils.hpp"

#include <libslic3r/TriangleMeshSlicer.hpp>
#include <libslic3r/SLA/SupportTreeMesher.hpp>
#include <libslic3r/BranchingTree/PointCloud.hpp>
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include <libslic3r/ConfigViews.hpp>
#include <libslic3r/Format/SL1_SVG.hpp>
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/FullConfigSLA.hpp"

#include <nanosvg/nanosvg.h>
#include <nanosvg/nanosvgrast.h>

namespace BB = Slic3r::Biz::Algorithms::BoundingBox;
namespace {

const char *const BELOW_PAD_TEST_OBJECTS[] = {
    "20mm_cube.obj",
    "V.obj",
};

const char *const AROUND_PAD_TEST_OBJECTS[] = {
    "20mm_cube.obj",
    "V.obj",
    "frog_legs.obj",
    "cube_with_concave_hole_enlarged.obj",
};

const char *const SUPPORT_TEST_MODELS[] = {
    "cube_with_concave_hole_enlarged_standing.obj",
    "A_upsidedown.obj",
    "extruder_idler.obj"
};

} // namespace

TEST_CASE("Flat pad geometry is valid", "[SLASupportGeneration]") {
    sla::PadConfig padcfg;
    
    // Disable wings
    padcfg.wall_height_mm = .0;
    
    for (auto &fname : BELOW_PAD_TEST_OBJECTS) test_pad(fname, padcfg);
}

TEST_CASE("WingedPadGeometryIsValid", "[SLASupportGeneration]") {
    sla::PadConfig padcfg;
    
    // Add some wings to the pad to test the cavity
    padcfg.wall_height_mm = 1.;
    
    for (auto &fname : BELOW_PAD_TEST_OBJECTS) test_pad(fname, padcfg);
}

TEST_CASE("FlatPadAroundObjectIsValid", "[SLASupportGeneration]") {
    sla::PadConfig padcfg;
    
    // Add some wings to the pad to test the cavity
    padcfg.wall_height_mm = 0.;
    // padcfg.embed_object.stick_stride_mm = 0.;
    padcfg.embed_object.enabled = true;
    padcfg.embed_object.everywhere = true;
    
    for (auto &fname : AROUND_PAD_TEST_OBJECTS) test_pad(fname, padcfg);
}

TEST_CASE("WingedPadAroundObjectIsValid", "[SLASupportGeneration]") {
    sla::PadConfig padcfg;
    
    // Add some wings to the pad to test the cavity
    padcfg.wall_height_mm = 1.;
    padcfg.embed_object.enabled = true;
    padcfg.embed_object.everywhere = true;
    
    for (auto &fname : AROUND_PAD_TEST_OBJECTS) test_pad(fname, padcfg);
}

TEST_CASE("DefaultSupports::ElevatedSupportGeometryIsValid", "[SLASupportGeneration]") {
    sla::SupportTreeConfig supportcfg;
    supportcfg.object_elevation_mm = 10.;
    
    for (auto fname : SUPPORT_TEST_MODELS) test_supports(fname, supportcfg);
}

TEST_CASE("DefaultSupports::FloorSupportGeometryIsValid", "[SLASupportGeneration]") {
    sla::SupportTreeConfig supportcfg;
    supportcfg.object_elevation_mm = 0;
    
    for (auto &fname: SUPPORT_TEST_MODELS) test_supports(fname, supportcfg);
}

TEST_CASE("DefaultSupports::ElevatedSupportsDoNotPierceModel", "[SLASupportGeneration]") {
    sla::SupportTreeConfig supportcfg;
    supportcfg.object_elevation_mm = 10.;

    for (auto fname : SUPPORT_TEST_MODELS)
        test_support_model_collision(fname, supportcfg);
}

TEST_CASE("DefaultSupports::FloorSupportsDoNotPierceModel", "[SLASupportGeneration]") {
    
    sla::SupportTreeConfig supportcfg;
    supportcfg.object_elevation_mm = 0;
    
    for (auto fname : SUPPORT_TEST_MODELS)
        test_support_model_collision(fname, supportcfg);
}

//TEST_CASE("BranchingSupports::ElevatedSupportGeometryIsValid", "[SLASupportGeneration][Branching]") {
//    sla::SupportTreeConfig supportcfg;
//    supportcfg.object_elevation_mm = 10.;
//    supportcfg.tree_type = sla::SupportTreeType::Branching;

//    for (auto fname : SUPPORT_TEST_MODELS) test_supports(fname, supportcfg);
//}

//TEST_CASE("BranchingSupports::FloorSupportGeometryIsValid", "[SLASupportGeneration][Branching]") {
//    sla::SupportTreeConfig supportcfg;
//    supportcfg.object_elevation_mm = 0;
//    supportcfg.tree_type = sla::SupportTreeType::Branching;

//    for (auto &fname: SUPPORT_TEST_MODELS) test_supports(fname, supportcfg);
//}


TEST_CASE("BranchingSupports::ElevatedSupportsDoNotPierceModel", "[SLASupportGeneration][Branching]") {

    sla::SupportTreeConfig supportcfg;
    supportcfg.object_elevation_mm = 10.;
    supportcfg.tree_type = Domain::sla::SupportTreeType::Branching;

    for (auto fname : SUPPORT_TEST_MODELS)
        test_support_model_collision(fname, supportcfg);
}

TEST_CASE("BranchingSupports::FloorSupportsDoNotPierceModel", "[SLASupportGeneration][Branching]") {

    sla::SupportTreeConfig supportcfg;
    supportcfg.object_elevation_mm = 0;
    supportcfg.tree_type = Domain::sla::SupportTreeType::Branching;

    for (auto fname : SUPPORT_TEST_MODELS)
        test_support_model_collision(fname, supportcfg);
}

TEST_CASE("InitializedRasterShouldBeNONEmpty", "[SLARasterOutput]") {
    // Default Prusa SL1 display parameters
    sla::Resolution res{2560, 1440};
    sla::PixelDim   pixdim{120. / res.width_px, 68. / res.height_px};
    
    sla::RasterGrayscaleAAGammaPower raster(res, pixdim, {}, 1.);
    REQUIRE(raster.resolution().width_px == res.width_px);
    REQUIRE(raster.resolution().height_px == res.height_px);
    REQUIRE(raster.pixel_dimensions().w_mm == Approx(pixdim.w_mm));
    REQUIRE(raster.pixel_dimensions().h_mm == Approx(pixdim.h_mm));
}

TEST_CASE("MirroringShouldBeCorrect", "[SLARasterOutput]") {
    sla::RasterBase::TMirroring mirrorings[] = {sla::RasterBase::NoMirror,
                                                sla::RasterBase::MirrorX,
                                                sla::RasterBase::MirrorY,
                                                sla::RasterBase::MirrorXY};

    sla::RasterBase::Orientation orientations[] =
        {sla::RasterBase::roLandscape, sla::RasterBase::roPortrait};
    
    for (auto orientation : orientations)
        for (auto &mirror : mirrorings)
            check_raster_transformations(orientation, mirror);
}


TEST_CASE("RasterizedPolygonAreaShouldMatch", "[SLARasterOutput]") {
    double disp_w = 120., disp_h = 68.;
    sla::Resolution res{2560, 1440};
    sla::PixelDim pixdim{disp_w / res.width_px, disp_h / res.height_px};
    
    double gamma = 1.;
    sla::RasterGrayscaleAAGammaPower raster(res, pixdim, {}, gamma);
    auto bb = BoundingBox({0, 0}, {scaled(disp_w), scaled(disp_h)});
    
    ExPolygon poly = square_with_hole(10.);
    poly.translate(BB::center(bb).x(), BB::center(bb).y());
    raster.draw(poly);
    
    double a = poly.area() / (scaled<double>(1.) * scaled(1.));
    double ra = raster_white_area(raster);
    double diff = std::abs(a - ra);
    
    REQUIRE(diff <= predict_error(poly, pixdim));
    
    raster.clear();
    poly = square_with_hole(60.);
    poly.translate(BB::center(bb).x(), BB::center(bb).y());
    raster.draw(poly);
    
    a = poly.area() / (scaled<double>(1.) * scaled(1.));
    ra = raster_white_area(raster);
    diff = std::abs(a - ra);
    
    REQUIRE(diff <= predict_error(poly, pixdim));
    
    sla::RasterGrayscaleAA raster0(res, pixdim, {}, [](double) { return 0.; });
    REQUIRE(raster_pxsum(raster0) == 0);
    
    raster0.draw(poly);
    ra = raster_white_area(raster);
    REQUIRE(raster_pxsum(raster0) == 0);
}


TEST_CASE("halfcone test", "[halfcone]") {
    sla::DiffBridge br{Vec3d{1., 1., 1.}, Vec3d{10., 10., 10.}, 0.25, 0.5};

    indexed_triangle_set m = sla::get_mesh(br, 45);

    namespace triangle_mesh = Biz::Algorithms::TriangleMesh;
    triangle_mesh::its_merge_vertices(m);
    its_write_obj(m, "Halfcone.obj");
}

TEST_CASE("SL1SVG layer cuts out holes and has a black background", "[SLARasterOutput]")
{
    const SLAPrintConfigView config;
    // A 20 mm square with a 10 mm square hole, in the center of the display, where mirroring and
    // rotating the display keep it.
    const Point center{
        scaled(config.get<double>("display_width") / 2.),
        scaled(config.get<double>("display_height") / 2.)
    };
    const auto square = [&center](double half_size)
    {
        const coord_t h = scaled(half_size);
        return Polygon{Points{
            center + Point{-h, -h},
            center + Point{h, -h},
            center + Point{h, h},
            center + Point{-h, h}
        }};
    };
    ExPolygon slice{square(10.)};
    slice.holes.push_back(square(5.));
    slice.holes.back().reverse();

    const auto data = create_sl1_svg_rasterizer(config)->create_file(ExPolygons{slice});
    std::string svg(data.begin(), data.end());
    // The slices are white, as on the printer display. They were invisible on a white page.
    CHECK(svg.find("background-color: black") != std::string::npos);

    // Render the layer as an SVG viewer does, one pixel per millimeter.
    std::unique_ptr<NSVGimage, decltype(&nsvgDelete)>
        image{nsvgParse(svg.data(), "mm", 25.4f), &nsvgDelete};
    REQUIRE(image);
    const int width  = int(std::round(image->width));
    const int height = int(std::round(image->height));
    REQUIRE(width > 30);
    REQUIRE(height > 30);
    std::vector<unsigned char> pixels(size_t(width) * size_t(height) * 4, 0);
    std::unique_ptr<NSVGrasterizer, decltype(&nsvgDeleteRasterizer)>
        rasterizer{nsvgCreateRasterizer(), &nsvgDeleteRasterizer};
    nsvgRasterize(
        rasterizer.get(),
        image.get(),
        0,
        0,
        1.f,
        pixels.data(),
        width,
        height,
        width * 4
    );
    const auto is_filled = [&](int x, int y)
    { return pixels[(size_t(y) * size_t(width) + size_t(x)) * 4 + 3] > 127; };

    const int x = width / 2;
    const int y = height / 2;
    // The hole was filled, because it was a separate path.
    CHECK_FALSE(is_filled(x, y));
    CHECK(is_filled(x + 7, y));
    CHECK(is_filled(x, y - 7));
    CHECK_FALSE(is_filled(x + 13, y));
}

TEST_CASE("SL1SVG layer skips a hole which collapses on the output grid", "[SLARasterOutput]")
{
    // Simplifying the slice repairs the self-intersecting small hole into a ring which collapses
    // to a point on the 0.1 mm grid of the paths. Its path data was "l" without coordinates, and
    // viewers which stop at such an error did not cut out the following 5 mm hole of the path.
    Domain::ConfigPackSLA config_pack;
    auto& printer = config_pack.sla_printer_settings.items;
    printer.opt("sla_output_precision").set<double>(0.1);
    printer.opt("display_width").set<double>(120.);
    printer.opt("display_height").set<double>(68.);
    printer.opt("display_orientation").set(Domain::SLADisplayOrientation::sladoLandscape);
    printer.opt("display_mirror_x").set<bool>(false);
    printer.opt("display_mirror_y").set<bool>(true);
    const SLAPrintConfigView config{std::make_shared<const Domain::FullConfigSLA>(
        config_pack,
        Domain::Preset::HwPrinterConfig{.technology = Domain::PrinterTechnology::SLA}
    )};

    // In units of 0.0001 mm
    const auto polygon = [](std::initializer_list<std::pair<coord_t, coord_t>> points)
    {
        Polygon result;
        for (const auto& [x, y] : points)
            result.points.emplace_back((x + 249800) * 100, (y + 250000) * 100);
        return result;
    };
    ExPolygon slice{
        polygon({{-150000, -150000}, {170000, -150000}, {170000, 170000}, {-150000, 170000}})
    };
    slice.holes.push_back(polygon(
        {{2369, 3208},
         {231, 2537},
         {3520, 3459},
         {4948, 5037},
         {4188, 2157},
         {399, 1521},
         {72, 2948},
         {914, 4343}}
    ));
    slice.holes.push_back(
        polygon({{30000, -80000}, {30000, -30000}, {80000, -30000}, {80000, -80000}})
    );

    const auto data = create_sl1_svg_rasterizer(config)->create_file(ExPolygons{slice});
    std::string svg(data.begin(), data.end());
    INFO(svg);
    CHECK(svg.find("l  z") == std::string::npos);

    std::unique_ptr<NSVGimage, decltype(&nsvgDelete)>
        image{nsvgParse(svg.data(), "px", 4.f * 25.4f), &nsvgDelete};
    REQUIRE(image);
    // Rendered with 4 pixels per millimeter, the 32 mm square minus the 5 mm hole is filled.
    const int width  = int(std::round(image->width));
    const int height = int(std::round(image->height));
    std::vector<unsigned char> pixels(size_t(width) * size_t(height) * 4, 0);
    std::unique_ptr<NSVGrasterizer, decltype(&nsvgDeleteRasterizer)>
        rasterizer{nsvgCreateRasterizer(), &nsvgDeleteRasterizer};
    nsvgRasterize(
        rasterizer.get(),
        image.get(),
        0,
        0,
        1.f,
        pixels.data(),
        width,
        height,
        width * 4
    );
    size_t filled = 0;
    for (size_t i = 3; i < pixels.size(); i += 4)
        if (pixels[i] > 127)
            ++filled;
    CHECK(double(filled) / 16. == Approx(32. * 32. - 5. * 5.).margin(5.));
}
