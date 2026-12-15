#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/TestUtils/HwConfigUtils.hpp"
#include "libslic3r/Arachne/PerimeterOrder.hpp"
#include "libslic3r/Arachne/WallToolPaths.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/Surface.hpp"
#include "clipper/clipper_z.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Flow.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/SVG.hpp"
#include "libslic3r/SlicingInput.hpp"
#include "libslic3r/Utils.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <sstream>
#include <tuple>

using namespace Slic3r;
using namespace Slic3r::Arachne;
using Domain::FullConfigFDM;
using Domain::ObjectSettings;
using Domain::FloatOrPercentage;
using Domain::VolumeSettings;

//#define ARACHNE_DEBUG_OUT

#ifdef ARACHNE_DEBUG_OUT
static void export_perimeters_to_svg(const std::string &path, const Polygons &contours, const std::vector<Arachne::VariableWidthLines> &perimeters, const ExPolygons &infill_area)
{
    double    stroke_width = scale_(0.03);
    BoundingBox bbox         = get_extents(contours);
    bbox.offset(scale_(1.));
    ::Slic3r::SVG svg(path.c_str(), bbox);

    svg.draw(infill_area, "cyan");

    for (const Arachne::VariableWidthLines &perimeter : perimeters)
        for (const Arachne::ExtrusionLine &extrusion_line : perimeter) {
            ThickPolyline thick_polyline = to_thick_polyline(extrusion_line);
            svg.draw({thick_polyline}, "green", "blue", stroke_width);
        }

    for (const Line &line : to_lines(contours))
        svg.draw(line, "red", stroke_width);
}
#endif

namespace {

PrintRegionConfigView get_region_config_view(
    const ObjectSettings& object_settings, const Domain::Preset::HwPrinterConfig& hw_config = Test::create_dummy_hw_config()
)
{
    const auto full_config{
        *prepare_slicing_input(Domain::ConfigPackFDM{}, {}, hw_config)
    };

    const VolumeSettings volume_settings{};
    PrintRegionConfigView result{
        full_config,
        Domain::PartialConfig{
            {object_settings},
            full_config->hw_config(),
        },
        {Domain::PartialConfig{
            {volume_settings},
            full_config->hw_config(),
        }}};
    result.finalize();
    return result;
}
} // namespace

TEST_CASE("Arachne - Closed ExtrusionLine", "[ArachneClosedExtrusionLine]") {
    Polygon poly = {
        Point(-40000000, 10000000),
        Point(-62480000, 10000000),
        Point(-62480000, -7410000),
        Point(-58430000, -7330000),
        Point(-58400000, -5420000),
        Point(-58720000, -4710000),
        Point(-58940000, -3870000),
        Point(-59020000, -3000000),
    };

    Polygons polygons    = {poly};
    coord_t  spacing     = 407079;
    coord_t  inset_count = 5;

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-closed-extrusion-line.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif

    for (VariableWidthLines &perimeter : perimeters)
        for (ExtrusionLine &el : perimeter)
            if (el.is_closed) {
                REQUIRE(el.junctions.front().p == el.junctions.back().p);
            }
}

// This test case was distilled from GitHub issue #8472.
// Where for wall_distribution_count == 3 sometime middle perimeter was missing.
TEST_CASE("Arachne - Missing perimeter - #8472", "[ArachneMissingPerimeter8472]") {
    Polygon poly = {
        Point(-9000000,  8054793),
        Point( 7000000,  8054793),
        Point( 7000000, 10211874),
        Point(-8700000, 10211874),
        Point(-9000000,  9824444)
    };

    Polygons polygons    = {poly};
    coord_t  spacing     = 437079;
    coord_t  inset_count = 3;

    ObjectSettings object_settings;
    object_settings.overrides.set("wall_distribution_count", 3);

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.2, get_region_config_view(object_settings), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-missing-perimeter-8472.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif

    REQUIRE(perimeters.size() == 3);
}

// This test case was distilled from GitHub issue #8593.
// Where on the symmetrical model, there were missing parts of extrusions in gear teeth based on model rotation.
TEST_CASE("Arachne - #8593 - Missing a part of the extrusion", "[ArachneMissingPartOfExtrusion8593]") {
    const Polygon poly_orig = {
        Point( 1800000, 28500000),
        Point( 1100000, 30000000),
        Point( 1000000, 30900000),
        Point(  600000, 32300000),
        Point( -600000, 32300000),
        Point(-1000000, 30900000),
        Point(-1100000, 30000000),
        Point(-1800000, 29000000),
    };

    coord_t  spacing     = 377079;
    coord_t  inset_count = 3;

    ObjectSettings object_settings;
    object_settings.overrides.set("min_bead_width", FloatOrPercentage{0.315});
    object_settings.overrides.set("wall_transition_angle", 40.0);
    object_settings.overrides.set("wall_transition_length", Domain::FloatOrPercentage{1.0});

    // This behavior seems to be related to the rotation of the input polygon.
    // There are specific angles in which this behavior is always triggered.
    for (const double angle : {0., -PI / 2., -PI / 15.}) {
        Polygon poly = poly_orig;
        if (angle != 0.)
            poly.rotate(angle);

        Polygons polygons    = {poly};
        Arachne::WallToolPaths wall_tool_paths(polygons, spacing, spacing, inset_count, 0, 0.2, get_region_config_view(object_settings), 0);
        wall_tool_paths.generate();
        std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
        {
            static int iRun = 0;
            export_perimeters_to_svg(debug_out_path("arachne-missing-part-of-extrusion-8593-%d.svg", iRun++), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
        }
#endif
    }
}

// This test case was distilled from GitHub issue #8573.
TEST_CASE("Arachne - #8573 - A gap in the perimeter - 1", "[ArachneGapInPerimeter8573_1]") {
    const Polygon poly = {
        Point(13960000,  500000),
        Point(13920000, 1210000),
        Point(13490000, 2270000),
        Point(12960000, 3400000),
        Point(12470000, 4320000),
        Point(12160000, 4630000),
        Point(12460000, 3780000),
        Point(12700000, 2850000),
        Point(12880000, 1910000),
        Point(12950000, 1270000),
        Point(13000000,  500000),
    };

    Polygons polygons    = {poly};
    coord_t  spacing     = 407079;
    coord_t  inset_count = 2;

//    print_object_config.wall_transition_angle = ConfigOptionFloat(20.);

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-gap-in-perimeter-1-8573.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif
}

// This test case was distilled from GitHub issue #8444.
TEST_CASE("Arachne - #8444 - A gap in the perimeter - 2", "[ArachneGapInPerimeter8444_2]") {
    const Polygon poly = {
        Point(14413938, 3825902),
        Point(16817613,  711749),
        Point(19653030,   67154),
        Point(20075592,  925370),
        Point(20245428, 1339788),
        Point(20493219, 2121894),
        Point(20570295, 2486625),
        Point(20616559, 2835232),
        Point(20631964, 3166882),
        Point(20591800, 3858877),
        Point(19928267, 2153012),
        Point(19723020, 1829802),
        Point(19482017, 1612364),
        Point(19344810, 1542433),
        Point(19200249, 1500902),
        Point(19047680, 1487200),
        Point(18631073, 1520777),
        Point(18377524, 1567627),
        Point(18132517, 1641174),
        Point(17896307, 1741360),
        Point(17669042, 1868075),
        Point(17449999, 2021790),
    };

    Polygons polygons    = {poly};
    coord_t  spacing     = 594159;
    coord_t  inset_count = 2;

    //    print_object_config.wall_transition_angle = ConfigOptionFloat(20.);

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.4, get_region_config_view({}), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-gap-in-perimeter-2-8444.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif
}

// This test case was distilled from GitHub issue #8528.
// There is a hole in the place where the number of perimeters is changing from 6 perimeters to 7 perimeters.
TEST_CASE("Arachne - #8528 - A hole when number of perimeters is changing", "[ArachneHoleOnPerimetersChange8528]") {
    const Polygon poly = {
        Point(-30000000, 27650000),
        Point(-30000000, 33500000),
        Point(-40000000, 33500000),
        Point(-40500000, 33500000),
        Point(-41100000, 33400000),
        Point(-41600000, 33200000),
        Point(-42100000, 32900000),
        Point(-42600000, 32600000),
        Point(-43000000, 32200000),
        Point(-43300000, 31700000),
        Point(-43600000, 31200000),
        Point(-43800000, 30700000),
        Point(-43900000, 30100000),
        Point(-43900000, 29600000),
        Point(-43957080, 25000000),
        Point(-39042920, 25000000),
        Point(-39042920, 27650000),
    };

    Polygons polygons    = {poly};
    coord_t  spacing     = 814159;
    coord_t  inset_count = 5;


    ObjectSettings object_settings;
    object_settings.overrides.set("min_bead_width", FloatOrPercentage{0.68});

    // Changing min_bead_width to 0.66 seems that resolve this issue, at least in this case.
    object_settings.overrides.set("min_bead_width", FloatOrPercentage{0.66});

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.4, get_region_config_view(object_settings), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-hole-on-perimeters-change-8528.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif
}

// This test case was distilled from GitHub issue #8528.
// There is an inconsistency between layers in length of the single perimeters.
TEST_CASE("Arachne - #8555 - Inconsistent single perimeter", "[ArachneInconsistentSinglePerimeter8555]") {
    const Polygon poly_0 = {
        Point(5527411, -38490007),
        Point(11118814, -36631169),
        Point(13529600, -36167120),
        Point(11300145, -36114514),
        Point(10484024, -36113916),
        Point(5037323, -37985945),
        Point(4097054, -39978866)
    };
    const Polygon poly_1 = {
        Point(5566841, -38517205),
        Point(11185208, -36649404),
        Point(13462719, -36211009),
        Point(11357290, -36161329),
        Point(10583855, -36160763),
        Point(5105952, -38043516),
        Point(4222019, -39917031)
    };
    const Polygon poly_2 = {
        Point(5606269, -38544404),
        Point(11251599, -36667638),
        Point(13391666, -36255700),
        Point(10683552, -36207653),
        Point(5174580, -38101085),
        Point(4346981, -39855197)
    };
    const Polygon poly_3 = {
        Point(5645699, -38571603),
        Point(11317993, -36685873),
        Point(13324786, -36299588),
        Point(10783383, -36254499),
        Point(5243209, -38158655),
        Point(4471947, -39793362)
    };
    const Polygon poly_4 = {
        Point(5685128, -38598801),
        Point(11384385, -36704108),
        Point(13257907, -36343476),
        Point(10883211, -36301345),
        Point(5311836, -38216224),
        Point(4596909, -39731528)
    };
    const Polygon poly_5 = {
        Point(5724558, -38626000),
        Point(11450778, -36722343),
        Point(13191026, -36387365),
        Point(10983042, -36348191),
        Point(5380466, -38273795),
        Point(4721874, -39669693)
    };

    Polygons polygons    = {poly_0, poly_1, poly_2, poly_3, poly_4, poly_5};
    coord_t  spacing     = 417809;
    coord_t  inset_count = 2;

    for (size_t poly_idx = 0; poly_idx < polygons.size(); ++poly_idx) {
        Polygons input_polygons{polygons[poly_idx]};
        Arachne::WallToolPaths wallToolPaths(input_polygons, spacing, spacing, inset_count, 0, 0.15, get_region_config_view({}), 0);
        wallToolPaths.generate();
        std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
        export_perimeters_to_svg(debug_out_path("arachne-inconsistent-single-perimeter-8555-%d.svg", poly_idx), input_polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif
    }
}

// This test case was distilled from GitHub issue #8633.
// Open perimeter extrusion is shorter on endpoints in comparison to closed perimeter.
TEST_CASE("Arachne - #8633 - Shorter open perimeter", "[ArachneShorterOpenPerimeter8633]") {
    const Polygon poly_0 = {
        Point(6507498, 4189461),
        Point(6460382, 3601960),
        Point(6390896, 3181097),
        Point(6294072, 2765838),
        Point(6170293, 2357794),

        Point(7090581, 2045388),
        Point(7232821, 2514293),
        Point(7344089, 2991501),
        Point(7423910, 3474969),
        Point(7471937, 3962592),
        Point(7487443, 4436235),
        Point(6515575, 4436235),
    };

    const Polygon poly_1 = {
        Point(6507498, 4189461),
        Point(6460382, 3601960),
        Point(6390896, 3181097),
        Point(6294072, 2765838),
        Point(6170293, 2357794),

        Point(6917958, 1586830),
        Point(7090552, 2045398),

        Point(7232821, 2514293),
        Point(7344089, 2991501),
        Point(7423910, 3474969),
        Point(7471937, 3962592),
        Point(7487443, 4436235),
        Point(6515575, 4436235),
    };

    Polygons polygons    = {poly_0, poly_1};
    coord_t  spacing     = 617809;
    coord_t  inset_count = 1;

    ObjectSettings object_settings;
    object_settings.overrides.set("min_bead_width", FloatOrPercentage{0.51});
    object_settings.overrides.set("min_feature_size", FloatOrPercentage{0.15});
    object_settings.overrides.set("wall_transition_length", Domain::FloatOrPercentage{0.6});

    for (size_t poly_idx = 0; poly_idx < polygons.size(); ++poly_idx) {
        Polygons input_polygons{polygons[poly_idx]};
        Arachne::WallToolPaths wallToolPaths(input_polygons, spacing, spacing, inset_count, 0, 0.15, get_region_config_view(object_settings), 0);
        wallToolPaths.generate();
        std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
        export_perimeters_to_svg(debug_out_path("arachne-shorter-open-perimeter-8633-%d.svg", poly_idx), input_polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif
    }
}

// This test case was distilled from GitHub issue #8597.
// There was just an issue with decrementing std::vector::begin() in a specific case.
TEST_CASE("Arachne - #8597 - removeSmallAreas", "[ArachneRemoveSmallAreas8597]") {
    const Polygon poly_0 = {
        Point(-38768167, -3636556),
        Point(-38763631, -3617883),
        Point(-38763925, -3617820),
        Point(-38990169, -3919539),
        Point(-38928506, -3919539),
    };

    const Polygon poly_1 = {
        Point(-39521732, -4480560),
        Point(-39383333, -4398498),
        Point(-39119825, -3925307),
        Point(-39165608, -3926212),
        Point(-39302205, -3959445),
        Point(-39578719, -4537002),
    };

    Polygons polygons    = {poly_0, poly_1};
    coord_t  spacing     = 407079;
    coord_t  inset_count = 2;

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-remove-small-areas-8597.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif

    REQUIRE(perimeters.size() == 1);
}

// Test case for missing infill that is probably caused by PolylineStitcher, which produced an open polyline.
TEST_CASE("Arachne - Missing infill", "[ArachneMissingInfill]") {
    const Polygon poly_0 = {
        Point( 5525881,  3649657),
        Point(  452351, -2035297),
        Point(-1014702, -2144286),
        Point(-5142096, -9101108),
        Point( 5525882, -9101108),
    };

     const Polygon poly_1 = {
        Point(1415524, -2217520),
        Point(1854189, -2113857),
        Point(1566974, -2408538),
    };

    const Polygon poly_2 = {
        Point(-42854, -3771357),
        Point(310500, -3783332),
        Point( 77735, -4059215),
    };

    Polygons polygons    = {poly_0, poly_1, poly_2};
    coord_t  spacing     = 357079;
    coord_t  inset_count = 2;

    Arachne::WallToolPaths wallToolPaths(polygons, spacing, spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wallToolPaths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wallToolPaths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-missing-infill.svg"), polygons, perimeters, union_ex(wallToolPaths.getInnerContour()));
#endif

//    REQUIRE(wallToolPaths.getInnerContour().size() == 1);
}

// This test case was distilled from GitHub issue #8849.
// Missing part of the model after simplifying generated tool-paths by simplifyToolPaths.
TEST_CASE("Arachne - #8849 - Missing part of model", "[ArachneMissingPart8849]") {
    const Polygon poly_0 = {
        Point(-29700000, -10600000),
        Point(-28200000, -10600000),
        Point( 20000000, -10600000),
        Point( 20000000, - 9900000),
        Point(-28200000, - 9900000),
        Point(-28200000,         0),
        Point(-29700000,         0),
    };

    Polygons polygons              = {poly_0};
    coord_t  ext_perimeter_spacing = 449999;
    coord_t  perimeter_spacing     = 757079;
    coord_t  inset_count           = 2;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.32, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-missing-part-8849.svg"), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
#endif

    [[maybe_unused]] int64_t total_extrusion_length = 0;
    for (Arachne::VariableWidthLines &perimeter : perimeters)
        for (Arachne::ExtrusionLine &extrusion_line : perimeter)
            total_extrusion_length += extrusion_line.getLength();

    // Total extrusion length should be around 30mm when the part is missing and around 120 when everything is ok.
    // REQUIRE(total_extrusion_length >= scaled<int64_t>(120.));
}

// This test case was distilled from GitHub issue #8446.
// Boost Voronoi generator produces non-planar Voronoi diagram with two intersecting linear Voronoi edges.
// Those intersecting edges are causing that perimeters are also generated in places where they shouldn't be.
TEST_CASE("Arachne - #8446 - Degenerated Voronoi diagram - Linear edges", "[ArachneDegeneratedDiagram8446LinearEdges]") {
    Polygon poly_0 = {
        Point( 42240656,  9020315),
        Point(  4474248, 42960681),
        Point( -4474248, 42960681),
        Point( -4474248, 23193537),
        Point( -6677407, 22661038),
        Point( -8830542, 21906307),
        Point( -9702935, 21539826),
        Point(-13110431, 19607811),
        Point(-18105334, 15167780),
        Point(-20675743, 11422461),
        Point(-39475413, 17530840),
        Point(-42240653,  9020315)
    };

    Polygons polygons              = {poly_0};
    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-degenerated-diagram-8446-linear-edges.svg"), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
#endif

    int64_t total_extrusion_length = 0;
    for (Arachne::VariableWidthLines &perimeter : perimeters)
        for (Arachne::ExtrusionLine &extrusion_line : perimeter)
            total_extrusion_length += extrusion_line.getLength();

    // Total extrusion length should be around 211.2mm when the part is ok and 212.1mm when it has perimeters in places where they shouldn't be.
    REQUIRE(total_extrusion_length <= scaled<int64_t>(211.5));
}

// This case is extracted from GH issue #8446, where Arachne generated perimeters in places where they shouldn't be.
// Without the repair of the Voronoi diagram, some perimeters are generated outside of the input polygon.
TEST_CASE(
    "Arachne - #8446 - Degenerated Voronoi diagram - Perimeters outside of the input polygon",
    "[ArachneDegeneratedDiagram8446PerimetersOutside]"
)
{
    Polygons polygons{
        Polygon{
            {28641817, -31810029},  {16783179, -15488019},  {18098941, -13928796},
            {19266221, -12259975},  {19828087, -11332706},  {20954186, -9056293},
            {21187496, -8524843},   {22151917, -5556671},   {22236592, -5206546},
            {22702465, -2486270},   {22792930, -1405888},   {22829495, 630357},
            {22681513, 2665168},    {41869187, 8899620},    {39103950, 17410146},
            {19916268, 11175694},   {18839928, 12908925},   {17750190, 14361887},
            {16905209, 15355690},   {15088243, 17130081},   {14654922, 17516166},
            {12130015, 19350631},   {11823235, 19539328},   {9380034, 20823027},
            {8380476, 21242930},    {6455198, 21906927},    {4474249, 22394979},
            {4474249, 42570094},    {-4474247, 42570094},   {-4474247, 22394979},
            {-6455200, 21906925},   {-8380470, 21242930},   {-9380039, 20823023},
            {-11629203, 19643225},  {-12130262, 19350447},  {-14655143, 17516010},
            {-14929445, 17282524},  {-16905267, 15355630},  {-17613525, 14534713},
            {-18839951, 12908885},  {-19916267, 11175694},  {-39103942, 17410146},
            {-41869183, 8899620},   {-22681506, 2665168},   {-22829491, 630352},
            {-22792925, -1405887},  {-22702459, -2486280},  {-22236586, -5206556},
            {-22151911, -5556674},  {-21187404, -8525116},  {-21050103, -8858162},
            {-19828076, -11332723}, {-19266218, -12259973}, {-18098937, -13928796},
            {-16783179, -15488019}, {-28641812, -31810029}, {-21402329, -37069822},
            {-9543694, -20747808},  {-7654198, -21517345},  {-5706315, -22111809},
            {-4650842, -22359626},  {-1919753, -22757162},  {-1560608, -22784828},
            {1560608, -22784828},   {1919765, -22757162},   {4650848, -22359625},
            {5706326, -22111807},   {7654210, -21517342},   {9543696, -20747809},
            {21402331, -37069822},
        },
    };

    coord_t ext_perimeter_spacing = 398496;
    coord_t perimeter_spacing     = 398496;
    coord_t inset_count           = 2;

    Arachne::WallToolPaths wall_tool_paths(
        polygons,
        ext_perimeter_spacing,
        perimeter_spacing,
        inset_count,
        0,
        0.24,
        get_region_config_view({}),
        0
    );
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

    const ExPolygons input_expolygons = union_ex(polygons);
    size_t junctions_outside          = 0;
    for (const Arachne::VariableWidthLines& perimeter : perimeters) {
        for (const Arachne::ExtrusionLine& extrusion_line : perimeter) {
            junctions_outside += std::ranges::count_if(
                extrusion_line.junctions,
                [&input_expolygons](const Arachne::ExtrusionJunction& junction)
                { return !Biz::Algorithms::ExPolygon::contains(input_expolygons, junction.p); }
            );
        }
    }

    REQUIRE(junctions_outside == 0);
}

// This test case was distilled from GitHub issue #8846.
// Boost Voronoi generator produces degenerated Voronoi diagram with one parabolic edge intersecting linear Voronoi edge.
// Those intersecting edges are causing that perimeters are also generated in places where they shouldn't be.
TEST_CASE("Arachne - #8846 - Degenerated Voronoi diagram - One Parabola", "[ArachneDegeneratedDiagram8846OneParabola]") {
    const Polygon poly_0 = {
        Point(101978540, -41304489),  Point(101978540, 41304489),
        Point(94709788, 42514051),    Point(94709788, 48052315),
        Point(93352716, 48052315),    Point(93352716, 42514052),
        Point(75903540, 42514051),    Point(75903540, 48052315),
        Point(74546460, 48052315),    Point(74546460, 42514052),
        Point(69634788, 42514051),    Point(69634788, 48052315),
        Point(68277708, 48052315),    Point(68277708, 42514051),
        Point(63366040, 42514051),    Point(63366040, 48052315),
        Point(62008960, 48052315),    Point(62008960, 42514051),
        Point(57097292, 42514051),    Point(57097292, 48052315),
        Point(55740212, 48052315),    Point(55740212, 42514052),
        Point(50828540, 42514052),    Point(50828540, 48052315),
        Point(49471460, 48052315),    Point(49471460, 42514051),
        Point(25753540, 42514051),    Point(25753540, 48052315),
        Point(24396460, 48052315),    Point(24396460, 42514051),
        Point(19484790, 42514052),    Point(19484790, 48052315),
        Point(18127710, 48052315),    Point(18127710, 42514051),
        Point(-5590210, 42514051),    Point(-5590210, 48052315),
        Point(-6947290, 48052315),    Point(-6947290, 42514051),
        Point(-11858960, 42514051),   Point(-11858960, 48052315),
        Point(-13216040, 48052315),   Point(-13216040, 42514051),
        Point(-18127710, 42514051),   Point(-18127710, 48052315),
        Point(-19484790, 48052315),   Point(-19484790, 42514052),
        Point(-49471460, 42514051),   Point(-49471460, 48052315),
        Point(-50828540, 48052315),   Point(-50828540, 42514052),
        Point(-55740212, 42514052),   Point(-55740212, 48052315),
        Point(-57097292, 48052315),   Point(-57097292, 42514051),
        Point(-68277708, 42514051),   Point(-68277708, 48052315),
        Point(-69634788, 48052315),   Point(-69634788, 42514051),
        Point(-74546460, 42514052),   Point(-74546460, 48052315),
        Point(-75903540, 48052315),   Point(-75903540, 42514051),
        Point(-80815204, 42514051),   Point(-80815204, 48052315),
        Point(-82172292, 48052315),   Point(-82172292, 42514051),
        Point(-87083956, 42514051),   Point(-87083956, 48052315),
        Point(-88441044, 48052315),   Point(-88441044, 42514051),
        Point(-99621460, 42514051),   Point(-99621460, 48052315),
        Point(-100978540, 48052315),  Point(-100978540, 42528248),
        Point(-101978540, 41304489),  Point(-101978540, -41304489),
        Point(-100978540, -48052315), Point(-99621460, -48052315),
    };

    Polygon poly_1 = {
        Point(-100671460, -40092775),
        Point(-100671460, 40092775),
        Point(100671460, 40092775),
        Point(100671460, -40092775),
    };

    Polygons polygons              = {poly_0, poly_1};
    coord_t  ext_perimeter_spacing = 607079;
    coord_t  perimeter_spacing     = 607079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-degenerated-diagram-8846-one-parabola.svg"), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
#endif

    int64_t total_extrusion_length = 0;
    for (Arachne::VariableWidthLines &perimeter : perimeters)
        for (Arachne::ExtrusionLine &extrusion_line : perimeter)
            total_extrusion_length += extrusion_line.getLength();

    // Total extrusion length should be around 1335mm when the part is ok and 1347mm when it has perimeters in places where they shouldn't be.
    REQUIRE(total_extrusion_length <= scaled<int64_t>(1335.));
}

// This test case was distilled from GitHub issue #9357.
// Boost Voronoi generator produces degenerated Voronoi diagram with two intersecting parabolic Voronoi edges.
// Those intersecting edges are causing that perimeters are also generated in places where they shouldn't be.
TEST_CASE("Arachne - #9357 - Degenerated Voronoi diagram - Two parabolas", "[ArachneDegeneratedDiagram9357TwoParabolas]") {
    const Polygon poly_0 = {
        Point(78998946, -11733905),
        Point(40069507,  -7401251),
        Point(39983905,  -6751055),
        Point(39983905,   8251054),
        Point(79750000,  10522762),
        Point(79983905,  10756667),
        Point(79983905,  12248946),
        Point(79950248,  12504617),
        Point(79709032,  12928156),
        Point(79491729,  13102031),
        Point(78998946,  13233905),
        Point(38501054,  13233905),
        Point(37258117,  12901005),
        Point(36349000,  11991885),
        Point(36100868,  11392844),
        Point(36016095,  10748947),
        Point(36016095,  -6751054),
        Point(35930493,  -7401249),
        Point(4685798,  -11733905),
    };

    Polygons polygons              = {poly_0};
    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-degenerated-diagram-9357-two-parabolas.svg"), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
#endif

    int64_t total_extrusion_length = 0;
    for (Arachne::VariableWidthLines &perimeter : perimeters)
        for (Arachne::ExtrusionLine &extrusion_line : perimeter)
            total_extrusion_length += extrusion_line.getLength();

    // Total extrusion length should be around 256mm when the part is ok and 293mm when it has perimeters in places where they shouldn't be.
    REQUIRE(total_extrusion_length <= scaled<int64_t>(256.));
}

// This test case was distilled from GitHub issue #8846.
// Boost Voronoi generator produces degenerated Voronoi diagram with some Voronoi edges intersecting input segments.
// Those Voronoi edges intersecting input segments are causing that perimeters are also generated in places where they shouldn't be.
TEST_CASE("Arachne - #8846 - Degenerated Voronoi diagram - Voronoi edges intersecting input segment", "[ArachneDegeneratedDiagram8846IntersectingInputSegment]") {
    const Polygon poly_0 = {
        Point( 60000000,  58000000),
        Point(-20000000,  53229451),
        Point( 49312250,  53229452),
        Point( 49443687,  53666225),
        Point( 55358348,  50908580),
        Point( 53666223,  49443687),
        Point( 53229452,  49312250),
        Point( 53229452, -49312250),
        Point( 53666014, -49443623),
        Point(-10000000, -58000000),
        Point( 60000000, -58000000),
    };

    Polygons polygons              = {poly_0};
    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.32, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-degenerated-diagram-8846-intersecting-input-segment.svg"), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
#endif

    int64_t total_extrusion_length = 0;
    for (Arachne::VariableWidthLines &perimeter : perimeters)
        for (Arachne::ExtrusionLine &extrusion_line : perimeter)
            total_extrusion_length += extrusion_line.getLength();

    // Total extrusion length should be around 500mm when the part is ok and 680mm when it has perimeters in places where they shouldn't be.
    REQUIRE(total_extrusion_length <= scaled<int64_t>(500.));
}

// This test case was distilled from GitHub issue #10034.
// In this test case previous rotation by PI / 6 wasn't able to fix non-planar Voronoi diagram.
TEST_CASE("Arachne - #10034 - Degenerated Voronoi diagram - That wasn't fixed by rotation by PI / 6", "[ArachneDegeneratedDiagram10034RotationNotWorks]") {
    Polygon poly_0 = {
        Point(43612632, -25179766), Point(58456010, 529710),    Point(51074898, 17305660),   Point(49390982, 21042355),
        Point(48102357, 23840161),  Point(46769686, 26629546),  Point(45835761, 28472742),   Point(45205450, 29623133),
        Point(45107431, 29878059),  Point(45069846, 30174950),  Point(45069846, 50759533),   Point(-45069846, 50759533),
        Point(-45069852, 29630557), Point(-45105780, 29339980), Point(-45179725, 29130704),  Point(-46443313, 26398986),
        Point(-52272109, 13471493), Point(-58205450, 95724),    Point(-29075091, -50359531), Point(29075086, -50359531),
    };

    Polygon poly_1 = {
        Point(-37733905, 45070445), Point(-37813254, 45116257), Point(-39353851, 47784650), Point(-39353851, 47876274),
        Point(-38632470, 49125743), Point(-38553121, 49171555), Point(-33833475, 49171555), Point(-33754126, 49125743),
        Point(-33032747, 47876277), Point(-33032747, 47784653), Point(-34007855, 46095721), Point(-34573350, 45116257),
        Point(-34652699, 45070445),
    };

    Polygon poly_2 = {
        Point(-44016799, 40706401), Point(-44116953, 40806555), Point(-44116953, 46126289), Point(-44016799, 46226443),
        Point(-42211438, 46226443), Point(-42132089, 46180631), Point(-40591492, 43512233), Point(-40591492, 43420609),
        Point(-41800123, 41327194), Point(-42132089, 40752213), Point(-42211438, 40706401),
    };

    Polygon poly_3 = {
        Point(6218189, 10966609),  Point(6138840, 11012421), Point(4598238, 13680817), Point(4598238, 13772441),  Point(6138840, 16440843),
        Point(6218189, 16486655),  Point(9299389, 16486655), Point(9378738, 16440843), Point(10919340, 13772441), Point(10919340, 13680817),
        Point(10149039, 12346618), Point(9378738, 11012421), Point(9299389, 10966609),
    };

    Polygon poly_4 = {
        Point(13576879, 6718065),  Point(13497530, 6763877),  Point(11956926, 9432278),  Point(11956926, 9523902),
        Point(13497528, 12192302), Point(13576877, 12238114), Point(16658079, 12238112), Point(16737428, 12192300),
        Point(18278031, 9523904),  Point(18278031, 9432280),  Point(17507729, 8098077),  Point(16737428, 6763877),
        Point(16658079, 6718065),
    };

    Polygons polygons = {
        poly_0, poly_1, poly_2, poly_3, poly_4,
    };

    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

#ifdef ARACHNE_DEBUG_OUT
    export_perimeters_to_svg(debug_out_path("arachne-degenerated-diagram-10034-rotation-not-works.svg"), polygons, perimeters, union_ex(wall_tool_paths.getInnerContour()));
#endif
}

TEST_CASE("Arachne - SPE-1837 - No perimeters generated", "[ArachneNoPerimetersGeneratedSPE1837]") {
    Polygon poly_0 = {
        Point( 10000000,  10000000),
        Point(-10000000,  10000000),
        Point(-10000000, -10000000),
        Point( 10000000, -10000000)
    };

    Polygons polygons              = {poly_0};
    coord_t  ext_perimeter_spacing = 300000;
    coord_t  perimeter_spacing     = 700000;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2,  get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

    REQUIRE(!perimeters.empty());
}

TEST_CASE("Arachne - SPE-2298 - Missing twin edge", "[ArachneMissingTwinEdgeSPE2298]") {
    Polygon poly_0 = {
        Point(45275325, -26003582),
        Point(46698318, -24091837),
        Point(45534079, - 7648226),
        Point(44427730,   6913138),
        Point(42406709,  31931594),
        Point(42041617,  31895427),
        Point(42556409,  25628802),
        Point(43129149,  18571997),
        Point(44061956,   6884616),
        Point(44482729,   1466404),
        Point(45172290, - 7674740),
        Point(46329004, -23890062),
        Point(46303776, -23895512),
        Point(45146815, - 7676652),
        Point(44457276,   1464203),
        Point(44036504,   6882422),
        Point(43103702,  18569730),
        Point(42015592,  31899494),
        Point(41650258,  31866937),
        Point(44100538,   1436619)
    };

    Polygons polygons = {poly_0};
    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

    REQUIRE(!perimeters.empty());
}

TEST_CASE("Arachne - SPE-2298 - Missing twin edge - 2", "[ArachneMissingTwinEdge2SPE2298]") {
    Polygon poly_0 = {
        Point(-8908308, -51405945),
        Point(-12709229, -51250796),
        Point(-12746335, -51233657),
        Point(-12830242, -51142897),
        Point(-12826443, -51134671),
        Point(-13181213, -51120650),
        Point(-13184646, -51206854),
        Point(-19253324, -50972142),
        Point(-19253413, -50972139),
        Point(-20427346, -50924668),
        Point(-20427431, -50924664),
        Point(-25802429, -50698485),
        Point(-25802568, -50698481),
        Point(-28983179, -50556020),
        Point(-28984425, -50555950),
        Point(-29799753, -50499586),
        Point(-29801136, -50499472),
        Point(-29856539, -50494137),
        Point(-29857834, -50493996),
        Point(-30921022, -50364409),
        Point(-30922312, -50364235),
        Point(-31012584, -50350908),
        Point(-31022222, -50358055),
        Point(-31060596, -50368155),
        Point(-31429495, -50322406),
        Point(-31460950, -50531962),
        Point(-31194587, -50578945),
        Point(-30054463, -50718244),
        Point(-28903516, -50799260),
        Point(-14217296, -51420133),
        Point(-8916965, -51624212)
    };

    Polygons polygons = {poly_0};
    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 1;

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view({}), 0);
    wall_tool_paths.generate();
    std::vector<Arachne::VariableWidthLines> perimeters = wall_tool_paths.getToolPaths();

    REQUIRE(!perimeters.empty());
}

TEST_CASE("Arachne - SPE-2496 - Negative extrusion width", "[Arachne_Negative_Extrusion_Width_SPE-2496]") {
    Polygon poly_0 = {
        Point(-4982523, -5994247),
        Point(-4700644, -6050605),
        Point( 5959771,  4609799),
        Point( 5901029,  4779898),
        Point( 5871716,  4899000),
        Point( 5864557,  5026026),
        Point( 5890832,  5722622),
        Point( 5870131,  5738234),
        Point( 5304622,  5553229),
        Point( 4580330,  5240254),
        Point( 4109435,  4998946),
        Point( 3606964,  4699087),
        Point( 2676357,  4015459),
        Point( 1076547,  2101298),
        Point(- 900993,    41373),
        Point(-1481954, - 514246),
        Point(-4119704, -2738265),
        Point(-4484070, -3261707),
        Point(-4628548, -3650430),
        Point(-4712361, -3810835),
        Point(-5329484, -4699252),
        Point(-5670086, -5625540),
        Point(-5727314, -6080805),
        Point(-5726304, -6081822)
    };

    Polygons polygons = {poly_0};
    coord_t  ext_perimeter_spacing = 407079;
    coord_t  perimeter_spacing     = 407079;
    coord_t  inset_count           = 3;

    ObjectSettings object_settings;
    object_settings.overrides.set("min_bead_width", FloatOrPercentage{0.1});

    Arachne::WallToolPaths wall_tool_paths(polygons, ext_perimeter_spacing, perimeter_spacing, inset_count, 0, 0.2, get_region_config_view(object_settings), 0);
    wall_tool_paths.generate();
    Arachne::Perimeters perimeters = wall_tool_paths.getToolPaths();

    bool has_negative_extrusion_width = false;
    for (const Arachne::Perimeter &perimeter : perimeters) {
        for (const Arachne::ExtrusionLine &extrusion_line : perimeter) {
            for (const Arachne::ExtrusionJunction &extrusion_junction : extrusion_line) {
                if (extrusion_junction.w <= 0.) {
                    has_negative_extrusion_width = true;
                }
            }
        }
    }

    REQUIRE(!has_negative_extrusion_width);
}

namespace {

Vec2d to_mm(const Point &p) { return p.cast<double>() * SCALING_FACTOR; }

// A circle of the given radius sampled by a regular polygon.
Polygon regular_polygon(const double radius, const size_t facets)
{
    Polygon circle;
    for (size_t i = 0; i < facets; ++i) {
        const double angle = 2. * M_PI * double(i) / double(facets);
        circle.points.emplace_back(scaled<coord_t>(radius * std::cos(angle)), scaled<coord_t>(radius * std::sin(angle)));
    }
    return circle;
}

// A bar 150 mm long and 8 mm high at its ends whose top side is an arc of the given radius sampled every 0.3 mm.
struct ArcBar
{
    static constexpr double length = 150.;
    static constexpr double height = 8.;
    double                  radius;

    double sagitta() const { return radius - std::sqrt(radius * radius - length * length / 4.); }
    // The centre of the arc, in mm.
    Vec2d center() const { return {0., height + sagitta() - radius}; }

    Polygon polygon() const
    {
        Polygon bar{Point(scaled<coord_t>(-length / 2.), 0), Point(scaled<coord_t>(length / 2.), 0)};
        constexpr size_t steps = 500;
        for (size_t i = 0; i <= steps; ++i) {
            const double x = length / 2. - length * double(i) / double(steps);
            bar.points.emplace_back(scaled<coord_t>(x), scaled<coord_t>(center().y() + std::sqrt(radius * radius - x * x)));
        }
        return bar;
    }
};

// The largest distance, in mm, of the path from the circle on which the centre of its bead should lie, over the
// points sampled along the path that the filter accepts. The filter applies to the samples, not to the ends of the
// segments, so that a chord spanning the whole arc is measured too.
double max_distance_from_circle(
    const Points &path, const Vec2d &center, const double radius, const std::function<bool(const Vec2d &)> &accept
)
{
    double max_distance = 0.;
    for (size_t i = 1; i < path.size(); ++i) {
        const Vec2d a = to_mm(path[i - 1]);
        const Vec2d b = to_mm(path[i]);
        const size_t samples = std::max<size_t>(64, size_t(std::ceil((b - a).norm() / 0.02)));
        for (size_t j = 0; j <= samples; ++j) {
            const Vec2d p = a + (b - a) * (double(j) / double(samples));
            if (accept(p))
                max_distance = std::max(max_distance, std::abs((p - center).norm() - radius));
        }
    }
    return max_distance;
}

// The outer wall of the given closed outline, generated with two walls of 0.407 mm spacing and the default
// configuration. The outline is simplified to the G-code resolution first, as the perimeter generator does
// before it runs Arachne.
Arachne::ExtrusionLine outer_wall(const Polygon &outline)
{
    const PrintRegionConfigView config = get_region_config_view({});
    const Polygons polygons = Biz::Algorithms::ExPolygon::simplify_to_polygons(
        ExPolygon(outline), scaled<double>(config.get<double>("gcode_resolution"))
    );
    REQUIRE(polygons.size() == 1);
    const coord_t          spacing = 407079;
    Arachne::WallToolPaths wall_tool_paths(polygons, spacing, spacing, 2, 0, 0.2, config, 0);
    const Arachne::Perimeters &perimeters = wall_tool_paths.generate();
    REQUIRE(!perimeters.empty());
    REQUIRE(perimeters.front().size() == 1);
    REQUIRE(perimeters.front().front().is_closed);
    return perimeters.front().front();
}

// The radius of the circle on which the centre of the outer bead of an outline arc of the given radius lies.
double bead_radius(const double outline_radius, const Arachne::ExtrusionLine &line)
{
    return outline_radius - unscaled<double>(line.junctions.front().w) / 2.;
}

// The arc side of an ArcBar, away from the corners of the bar.
bool on_arc(const Vec2d &p) { return std::abs(p.x()) < 70. && p.y() > ArcBar::height / 2.; }

} // namespace

// GitHub issue #178 (upstream prusa3d/PrusaSlicer#14064): on a long, gently curved side, removing the nearly
// colinear vertices of the outline let the chords of the outer wall grow until they were further off the
// model than Arachne's own simplification limit, meshfix_maximum_deviation.
TEST_CASE("Arachne - #178 - A large-radius arc stays within the Arachne deviation", "[Arachne][ArachneArcDeviation178]")
{
    const ArcBar                 bar{GENERATE(4000., 10000.)};
    const Arachne::ExtrusionLine wall = outer_wall(bar.polygon());
    for (const Arachne::ExtrusionJunction &junction : wall)
        if (on_arc(to_mm(junction.p)))
            REQUIRE(junction.w == wall.junctions.front().w);

    const double deviation = max_distance_from_circle(to_points(wall), bar.center(), bead_radius(bar.radius, wall), on_arc);
    CAPTURE(bar.radius, wall.size(), deviation);
    CHECK(deviation <= unscaled<double>(meshfix_maximum_deviation) + 0.001);
}

// The bound only keeps vertices that the angle rule alone would remove from a long, gently curved side. A
// tighter arc and a cylinder do not have such vertices, so their outer walls stay as they were.
TEST_CASE("Arachne - #178 - A tighter arc and a cylinder keep their walls", "[Arachne][ArachneArcDeviation178]")
{
    const ArcBar                 bar{1875.};
    const Arachne::ExtrusionLine bar_wall      = outer_wall(bar.polygon());
    const Arachne::ExtrusionLine cylinder_wall = outer_wall(regular_polygon(20., 2048));
    const double bar_deviation = max_distance_from_circle(to_points(bar_wall), bar.center(), bead_radius(bar.radius, bar_wall), on_arc);
    const double cylinder_deviation = max_distance_from_circle(
        to_points(cylinder_wall), Vec2d::Zero(), bead_radius(20., cylinder_wall), [](const Vec2d &) { return true; }
    );
    CAPTURE(bar_wall.size(), cylinder_wall.size(), bar_deviation, cylinder_deviation);
    // The numbers of points before the bound.
    constexpr size_t bar_points      = 16;
    constexpr size_t cylinder_points = 129;
    CHECK(bar_wall.size() == bar_points);
    CHECK(cylinder_wall.size() == cylinder_points);
}

namespace {

// A square frame centred at the origin, with a square hole of `hole` mm and walls `wall` mm thick.
Polygons square_frame(const double hole, const double wall)
{
    const coord_t h = scaled<coord_t>(hole / 2.);
    const coord_t o = scaled<coord_t>(hole / 2. + wall);
    return {Polygon{Point(-o, -o), Point(o, -o), Point(o, o), Point(-o, o)},
            Polygon{Point(-h, -h), Point(-h, h), Point(h, h), Point(h, -h)}};
}

// The area that Arachne lines cover when printed. Every segment is a trapezoid between discs at its junctions, of the
// extrusion width PerimeterGenerator makes of a junction width: the width plus layer_height * (1 - pi / 4).
Polygons arachne_coverage(const std::vector<VariableWidthLines> &toolpaths, const double layer_height)
{
    const double extra = scaled<double>(layer_height * (1. - 0.25 * M_PI));
    const auto   disc  = [](const Point &centre, const double r) {
        constexpr int n = 32;
        Polygon       out;
        for (int i = 0; i < n; ++i) {
            const double a = 2. * M_PI * i / n;
            out.points.emplace_back(centre + Point(coord_t(std::round(r * std::cos(a))), coord_t(std::round(r * std::sin(a)))));
        }
        return out;
    };
    Polygons out;
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines) {
            const size_t n = line.junctions.size();
            for (size_t i = 0; i < n; ++i) {
                const ExtrusionJunction &a  = line.junctions[i];
                const double             ra = (double(a.w) + extra) / 2.;
                out.emplace_back(disc(a.p, ra));
                if (i + 1 == n && !line.is_closed)
                    break;
                const ExtrusionJunction &b   = line.junctions[(i + 1) % n];
                const Vec2d              d   = (b.p - a.p).cast<double>();
                const double             len = d.norm();
                if (len < 1.)
                    continue;
                const Vec2d  normal(-d.y() / len, d.x() / len);
                const double rb = (double(b.w) + extra) / 2.;
                // Counter-clockwise, as the discs.
                out.emplace_back(Polygon{a.p - (normal * ra).cast<coord_t>(), b.p - (normal * rb).cast<coord_t>(),
                                         b.p + (normal * rb).cast<coord_t>(), a.p + (normal * ra).cast<coord_t>()});
            }
        }
    return out;
}

struct Pocket
{
    double area; // mm^2
    Vec2d  centre; // mm
};

// The pockets that the lines enclose completely: the holes of the covered area, up to 1 mm^2.
std::vector<Pocket> enclosed_pockets(const Polygons &coverage)
{
    std::vector<Pocket> out;
    for (const ExPolygon &expolygon : union_ex(coverage))
        for (const Polygon &hole : expolygon.holes) {
            const double area = std::abs(unscaled(unscaled(Biz::Algorithms::Polygon::area(hole))));
            if (area > 1.)
                continue;
            Vec2d centre = Vec2d::Zero();
            for (const Point &p : hole.points)
                centre += unscaled(p);
            out.push_back({area, centre / double(hole.points.size())});
        }
    return out;
}

struct FrameWalls
{
    std::vector<VariableWidthLines> toolpaths;
    std::vector<Pocket>             pockets;
    double                          min_feature_size; // mm
};

// Arachne walls of an outline for the given nozzle: `perimeters` beads 1.125 times the nozzle wide (0.45 mm for 0.4,
// 0.9 mm for 0.8) at layers half the nozzle high, as PerimeterGenerator::process_arachne() computes them.
FrameWalls walls_of(const Polygons &outline, const float nozzle, const int perimeters)
{
    const float    width = 1.125f * nozzle, layer_height = 0.5f * nozzle;
    const Flow     flow(width, layer_height, nozzle);
    const coord_t  spacing = flow.scaled_spacing();
    const Polygons input   = offset(outline, -float(scaled<double>(width) - double(spacing)) / 2.f);

    const PrintRegionConfigView config = get_region_config_view({}, Test::create_dummy_hw_config(1, nozzle));
    Arachne::WallToolPaths      wall_tool_paths(input, spacing, spacing, perimeters, 0, layer_height, config, 0);
    FrameWalls                  out;
    out.toolpaths = wall_tool_paths.getToolPaths();
    out.pockets   = enclosed_pockets(arachne_coverage(out.toolpaths, layer_height));
    // As WallToolPaths reads it: a percentage is of the nozzle diameter.
    out.min_feature_size = config.get<std::vector<Domain::FloatOrPercentage>>("min_feature_size").front().get_abs_value(nozzle);
    return out;
}

// Arachne walls of a square frame with a 20 mm hole, for a 0.8 mm nozzle: `perimeters` beads 0.9 mm wide at 0.4 mm
// layers (#176 triage case: `--perimeters 4`, all widths 0.9).
FrameWalls frame_walls(const double wall, const int perimeters) { return walls_of(square_frame(20., wall), 0.8f, perimeters); }

// A cross centred at the origin: two bars `length` mm long and `width` mm wide.
Polygons cross(const double length, const double width)
{
    const coord_t l = scaled<coord_t>(length / 2.);
    const coord_t w = scaled<coord_t>(width / 2.);
    return union_(Polygons{Polygon{Point(-l, -w), Point(l, -w), Point(l, w), Point(-l, w)},
                           Polygon{Point(-w, -l), Point(w, -l), Point(w, l), Point(-w, l)}});
}

// Distance in mm from `p` to the nearest inner corner of the frame of square_frame(20., wall).
double distance_to_inner_corner(const Vec2d &p)
{
    return Vec2d(std::abs(p.x()) - 10., std::abs(p.y()) - 10.).norm();
}

// The single beads that generateLocalMaximaSingleBeads() adds: odd lines of 6 junctions on a circle of a radius of
// an eighth of their width.
size_t count_dots(const std::vector<VariableWidthLines> &toolpaths)
{
    size_t n = 0;
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines) {
            if (!line.is_odd || line.junctions.size() != 6)
                continue;
            Vec2d centre = Vec2d::Zero();
            for (const ExtrusionJunction &j : line.junctions)
                centre += unscaled(j.p);
            centre /= 6.;
            bool small = true;
            for (const ExtrusionJunction &j : line.junctions)
                small &= (unscaled(j.p) - centre).norm() <= unscaled(j.w) / 8. + 0.001;
            n += small;
        }
    return n;
}

// The junctions where a line turns back onto itself: the junctions before and after it are at the same place.
size_t count_retraced_junctions(const std::vector<VariableWidthLines> &toolpaths)
{
    size_t n = 0;
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines) {
            const size_t size = line.junctions.size();
            if (size < 3)
                continue;
            for (size_t i = 0; i < size; ++i) {
                if (!line.is_closed && (i == 0 || i + 1 == size))
                    continue;
                const Point &prev = line.junctions[(i + size - 1) % size].p;
                const Point &next = line.junctions[(i + 1) % size].p;
                n += (prev - next).cast<double>().norm() < scaled<double>(0.001);
            }
        }
    return n;
}

// The lines whose junctions are all at one place.
size_t count_degenerate_lines(const std::vector<VariableWidthLines> &toolpaths)
{
    size_t n = 0;
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines)
            n += std::all_of(line.junctions.begin(), line.junctions.end(), [&line](const ExtrusionJunction &j) {
                return (j.p - line.junctions.front().p).cast<double>().norm() < scaled<double>(0.001);
            });
    return n;
}

// The narrowest junction within `distance` mm of an inner corner of the frame, in mm; of the odd (single middle
// bead) lines only if `odd_only`.
double min_width_near_inner_corners(const std::vector<VariableWidthLines> &toolpaths, const double distance, const bool odd_only = false)
{
    double out = std::numeric_limits<double>::max();
    for (const VariableWidthLines &lines : toolpaths)
        for (const ExtrusionLine &line : lines) {
            if (odd_only && !line.is_odd)
                continue;
            for (const ExtrusionJunction &j : line.junctions)
                if (distance_to_inner_corner(unscaled(j.p)) <= distance)
                    out = std::min(out, unscaled(j.w));
        }
    return out;
}

// The necks plate of the E19 corpus: a 60 x 24 mm plate with two rows of nine holes 5 mm in diameter (180 facets),
// placed as the CLI places it, centred at (125, 105). The i-th holes come 0.5 + 0.2 i mm close to the long edges,
// and neighbouring holes leave necks about 1.5 mm wide between them.
ExPolygons necks_plate()
{
    const Vec2d   origin{95., 93.};
    const auto    at = [&origin](const double x, const double y) { return Point(scaled<coord_t>(origin.x() + x), scaled<coord_t>(origin.y() + y)); };
    const Polygon plate{at(0., 0.), at(60., 0.), at(60., 24.), at(0., 24.)};
    Polygons      holes;
    for (int i = 0; i < 9; ++i) {
        const double x    = 4. + 6.5 * i;
        const double neck = 0.5 + 0.2 * i;
        for (const double y : {2.5 + neck, 24. - 2.5 - neck}) {
            Polygon hole;
            for (size_t k = 0; k < 180; ++k) {
                const double angle = 2. * M_PI * double(k) / 180.;
                hole.points.emplace_back(at(x + 2.5 * std::cos(angle), y + 2.5 * std::sin(angle)));
            }
            holes.emplace_back(std::move(hole));
        }
    }
    return diff_ex(Polygons{plate}, holes);
}

// The Arachne walls of the necks plate as PerimeterGenerator::process_arachne() computes them: three perimeters
// 0.45 mm wide for a 0.4 mm nozzle, from the outline simplified to the G-code resolution and offset to the spacing.
Arachne::Perimeters necks_plate_walls(const float layer_height)
{
    const PrintRegionConfigView config = get_region_config_view({});
    const Flow                  flow(0.45f, layer_height, 0.4f);
    const coord_t               spacing = flow.scaled_spacing();
    Polygons                    simplified;
    for (const ExPolygon &expolygon : necks_plate())
        append(simplified, Biz::Algorithms::ExPolygon::simplify_to_polygons(expolygon, scaled<double>(config.get<double>("gcode_resolution"))));
    const Polygons input = offset(simplified, -float(flow.scaled_width() - spacing) / 2.f);

    Arachne::WallToolPaths wall_tool_paths(input, spacing, spacing, 3, 0, layer_height, config, 0);
    return wall_tool_paths.getToolPaths();
}

double length_mm(const Arachne::ExtrusionLine &line) { return unscaled<double>(line.getLength()); }

// Whether the beads of two extrusions touch: a point sampled along one lies within half the sum of their widths,
// plus the Arachne simplification deviation, of a segment of the other.
bool beads_touch(const Arachne::ExtrusionLine &a, const Arachne::ExtrusionLine &b)
{
    const double tolerance = unscaled<double>(meshfix_maximum_deviation);
    for (size_t i = 1; i < a.size(); ++i) {
        const Vec2d  a0 = to_mm(a.junctions[i - 1].p), a1 = to_mm(a.junctions[i].p);
        const double aw = unscaled<double>(std::max(a.junctions[i - 1].w, a.junctions[i].w));
        const size_t samples = std::max<size_t>(1, size_t(std::ceil((a1 - a0).norm() / 0.01)));
        for (size_t k = 0; k <= samples; ++k) {
            const Vec2d p = a0 + (a1 - a0) * (double(k) / double(samples));
            for (size_t j = 1; j < b.size(); ++j) {
                const Vec2d  b0 = to_mm(b.junctions[j - 1].p), b1 = to_mm(b.junctions[j].p);
                const double bw = unscaled<double>(std::max(b.junctions[j - 1].w, b.junctions[j].w));
                const double t  = (b1 - b0).squaredNorm() > 0. ? std::clamp((p - b0).dot(b1 - b0) / (b1 - b0).squaredNorm(), 0., 1.) : 0.;
                if ((b0 + t * (b1 - b0) - p).norm() <= (aw + bw) / 2. + tolerance)
                    return true;
            }
        }
    }
    return false;
}

// The open extrusions shorter than 1 mm that are ordered before a closed extrusion they touch.
size_t short_open_extrusions_before_touched_closed(const Arachne::PerimeterOrder::PerimeterExtrusions &ordered)
{
    size_t count = 0;
    for (size_t i = 0; i < ordered.size(); ++i) {
        const Arachne::ExtrusionLine &line = ordered[i].extrusion;
        if (line.is_closed || length_mm(line) >= 1.)
            continue;
        for (size_t j = i + 1; j < ordered.size(); ++j)
            if (ordered[j].extrusion.is_closed && beads_touch(line, ordered[j].extrusion)) {
                UNSCOPED_INFO("open line of " << length_mm(line) << " mm at " << to_mm(line.junctions.front().p).transpose()
                                              << " comes before a closed line it touches (inset " << ordered[j].extrusion.inset_idx << ")");
                ++count;
                break;
            }
    }
    return count;
}

// A closed square extrusion, clockwise as Arachne makes contours, with the given half size in mm.
Arachne::ExtrusionLine square_loop(const double half_size, const size_t inset_idx)
{
    Arachne::ExtrusionLine loop(inset_idx, false, true);
    for (const Vec2d &corner : {Vec2d(-1., -1.), Vec2d(-1., 1.), Vec2d(1., 1.), Vec2d(1., -1.), Vec2d(-1., -1.)})
        loop.junctions.emplace_back(Point(scaled<coord_t>(half_size * corner.x()), scaled<coord_t>(half_size * corner.y())), scaled<coord_t>(0.45), coord_t(inset_idx));
    return loop;
}

} // namespace

// GitHub issue #176: in a wall filled with beads, Arachne left a hole on both sides of the corner bisector at every
// inner corner (0.267 mm^2 in G-code of a 5 mm frame with a 0.8 mm nozzle). The corner is a local maximum of the
// wall thickness with an odd beading, but only its own node got the middle bead, as a single small bead. On the way
// up to it the middle bead lay above the nodes and was skipped, leaving the gap between the side beads empty.
TEST_CASE("Arachne - #176 - No holes at the inner corners of a wall filled with beads", "[Arachne][ArachneInnerCorner176]")
{
    // The walls whose inner corners have an odd beading: 5 beads at 3.5 mm, 7 beads at 5 mm.
    const double     wall  = GENERATE(3.5, 5.);
    const FrameWalls walls = frame_walls(wall, 4);

    double             largest = 0.;
    std::ostringstream report;
    for (const Pocket &pocket : walls.pockets) {
        const double distance = distance_to_inner_corner(pocket.centre);
        report << "(" << pocket.centre.x() << ", " << pocket.centre.y() << "): " << pocket.area << " mm2, " << distance << " mm from the corner; ";
        if (distance <= 3.)
            largest = std::max(largest, pocket.area);
    }
    const size_t      dots           = count_dots(walls.toolpaths);
    const size_t      pockets        = walls.pockets.size();
    const std::string pockets_report = report.str();
    const double      min_width      = min_width_near_inner_corners(walls.toolpaths, 3.5);
    const size_t      retraced       = count_retraced_junctions(walls.toolpaths);
    const size_t      degenerate     = count_degenerate_lines(walls.toolpaths);
    const double      min_odd_width  = min_width_near_inner_corners(walls.toolpaths, 3.5, true);
    const double      floor          = walls.min_feature_size;
    CAPTURE(wall, dots, pockets, pockets_report, largest, min_width, retraced, degenerate, min_odd_width, floor);
    CHECK(largest <= 0.1);
    // The middle bead reaches the corner, so no single bead is printed on top of it.
    CHECK(dots == 0);
    // The middle bead is printed once, not out and back, and leaves no empty lines.
    CHECK(retraced == 0);
    CHECK(degenerate == 0);
    // The thin ends of the middle bead, narrower than the minimum feature size, are left out.
    REQUIRE(floor > 0.);
    CHECK(min_odd_width >= floor);
}

// The frames whose inner corners have an even beading, or whose walls leave room for infill, keep their walls. This
// pins the counts of lines and points only: it guards against the change reaching corners with an even beading.
TEST_CASE("Arachne - #176 - Walls with an even beading at the inner corners are unchanged", "[Arachne][ArachneInnerCorner176]")
{
    const auto [wall, perimeters, lines, points] = GENERATE(table<double, int, size_t, size_t>({
        {4.5, 4, 12, 100}, // 6 beads at the corner
        {5., 2, 4, 53},    // 2 perimeters, the rest is infill
    }));
    const FrameWalls walls = frame_walls(wall, perimeters);
    size_t           n_lines = 0, n_points = 0;
    for (const VariableWidthLines &ls : walls.toolpaths)
        for (const ExtrusionLine &line : ls) {
            ++n_lines;
            n_points += line.junctions.size();
        }
    CAPTURE(wall, perimeters);
    CHECK(n_lines == lines);
    CHECK(n_points == points);
}

// The centre of a disc is a local maximum with an odd beading too, but its neighbours that keep the middle bead do not
// join into a line through it. The single bead at the centre must stay there: without it, the centre is a hole.
TEST_CASE("Arachne - #176 - The centre of a disc stays filled", "[Arachne][ArachneInnerCorner176]")
{
    const auto [radius, nozzle, perimeters] = GENERATE(table<double, float, int>({
        {3.1, 0.8f, 5},
        {3.1, 0.8f, 8},
        {3.8, 0.8f, 5},
        {3.8, 0.8f, 8},
        {4.5, 0.8f, 8},
        {3.1, 0.4f, 8},
    }));
    const FrameWalls walls = walls_of({regular_polygon(radius, 128)}, nozzle, perimeters);

    double largest = 0.;
    for (const Pocket &pocket : walls.pockets)
        largest = std::max(largest, pocket.area);
    const size_t pockets = walls.pockets.size();
    const size_t dots    = count_dots(walls.toolpaths);
    CAPTURE(radius, nozzle, perimeters, pockets, largest, dots);
    CHECK(largest <= 0.1);
}

// At the centre of a cross the middle bead is kept from the four inner corners up to the same local maximum. It must
// be generated once there, not once from each side of the skeleton, which printed it out and back.
TEST_CASE("Arachne - #176 - The middle bead at the centre of a cross is printed once", "[Arachne][ArachneInnerCorner176]")
{
    const int        perimeters = GENERATE(2, 3, 5, 8);
    const FrameWalls walls      = walls_of(cross(16., 1.7), 0.8f, perimeters);

    const size_t retraced   = count_retraced_junctions(walls.toolpaths);
    const size_t degenerate = count_degenerate_lines(walls.toolpaths);
    double       largest    = 0.;
    for (const Pocket &pocket : walls.pockets)
        largest = std::max(largest, pocket.area);
    CAPTURE(perimeters, retraced, degenerate, largest);
    CHECK(retraced == 0);
    CHECK(degenerate == 0);
}

// GitHub issue #177 (upstream prusa3d/PrusaSlicer#13214): in a neck about three beads wide, the inner walls of the
// two holes merge into one bead, and Arachne left the middle of that bead as a separate open line about 0.2-0.35 mm
// long. It was printed first, as a lone dot, and the walls were then laid against and over it, leaving a blob. Each such
// short open line must come after the closed walls it touches.
TEST_CASE("Arachne - #177 - Short open lines of the necks plate come after the walls they touch", "[Arachne][ArachneStubs177]")
{
    const float layer_height             = GENERATE(0.1f, 0.2f);
    const bool  external_perimeters_first = GENERATE(false, true);
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
        Arachne::PerimeterOrder::ordered_perimeter_extrusions(necks_plate_walls(layer_height), external_perimeters_first);
    CAPTURE(layer_height, external_perimeters_first);
    CHECK(short_open_extrusions_before_touched_closed(ordered) == 0);
}

// The ordering on its own, independent of the toolpaths: a 0.6 mm open line inside two loops, touching the inner
// one. Ordered inner walls first, it was printed before both loops.
TEST_CASE("Arachne - #177 - A short open line comes after the loop it touches", "[Arachne][ArachneStubs177]")
{
    const bool external_perimeters_first = GENERATE(false, true);

    Arachne::ExtrusionLine stub(2, true, false);
    stub.junctions.emplace_back(Point(scaled<coord_t>(-0.3), scaled<coord_t>(1.55)), scaled<coord_t>(0.45), 2);
    stub.junctions.emplace_back(Point(scaled<coord_t>(0.3), scaled<coord_t>(1.55)), scaled<coord_t>(0.45), 2);
    const Arachne::Perimeters perimeters{{square_loop(2.45, 0)}, {square_loop(2., 1)}, {stub}};

    const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
        Arachne::PerimeterOrder::ordered_perimeter_extrusions(perimeters, external_perimeters_first);
    REQUIRE(ordered.size() == 3);
    CAPTURE(external_perimeters_first);
    CHECK(short_open_extrusions_before_touched_closed(ordered) == 0);
    // The loops keep their order: the inner one first unless the external perimeters go first.
    const auto position = [&ordered](const size_t inset_idx) {
        return std::find_if(ordered.begin(), ordered.end(), [inset_idx](const auto &e) { return e.extrusion.inset_idx == inset_idx; }) - ordered.begin();
    };
    CHECK((position(1) < position(0)) != external_perimeters_first);
}

namespace {

// A closed square extrusion with the given half size in mm around a centre, oriented as Arachne orients them:
// clockwise for a contour, counterclockwise for a hole.
Arachne::ExtrusionLine square_around(
    const Vec2d& centre,
    const double half_size,
    const size_t inset_idx,
    const bool hole    = false,
    const double width = 0.45
)
{
    Arachne::ExtrusionLine loop = square_loop(half_size, inset_idx);
    for (Arachne::ExtrusionJunction& junction : loop.junctions) {
        junction.p += Point(scaled<coord_t>(centre.x()), scaled<coord_t>(centre.y()));
        junction.w = scaled<coord_t>(width);
    }
    if (hole)
        std::reverse(loop.junctions.begin(), loop.junctions.end());
    return loop;
}

Polygon circle_polygon(const Vec2d& centre, const double radius, const size_t facets = 96)
{
    Polygon out;
    for (size_t k = 0; k < facets; ++k) {
        const double angle = 2. * M_PI * double(k) / double(facets);
        out.points.emplace_back(Point(
            scaled<coord_t>(centre.x() + radius * std::cos(angle)),
            scaled<coord_t>(centre.y() + radius * std::sin(angle))
        ));
    }
    return out;
}

// The Arachne walls of a region as PerimeterGenerator::process_arachne() computes them, for a 0.4 mm nozzle and
// perimeters 0.45 mm wide at a layer height of 0.2 mm.
Arachne::Perimeters arachne_walls(const ExPolygons& region, const size_t perimeters)
{
    const PrintRegionConfigView config = get_region_config_view({});
    const Flow flow(0.45f, 0.2f, 0.4f);
    const coord_t spacing = flow.scaled_spacing();
    Polygons simplified;
    for (const ExPolygon& expolygon : region)
        append(
            simplified,
            Biz::Algorithms::ExPolygon::simplify_to_polygons(
                expolygon,
                scaled<double>(config.get<double>("gcode_resolution"))
            )
        );
    const Polygons input = offset(simplified, -float(flow.scaled_width() - spacing) / 2.f);

    Arachne::WallToolPaths wall_tool_paths(input, spacing, spacing, perimeters, 0, 0.2f, config, 0);
    return wall_tool_paths.getToolPaths();
}

size_t count_closed_inner(const Arachne::PerimeterOrder::PerimeterExtrusions& ordered)
{
    return std::count_if(
        ordered.begin(),
        ordered.end(),
        [](const auto& e) { return e.extrusion.is_closed && e.extrusion.inset_idx > 0; }
    );
}

// The closed external perimeters that are ordered before a closed inner perimeter they touch.
size_t external_perimeters_before_touched_inner(
    const Arachne::PerimeterOrder::PerimeterExtrusions& ordered
)
{
    size_t count = 0;
    for (size_t i = 0; i < ordered.size(); ++i) {
        const Arachne::ExtrusionLine& line = ordered[i].extrusion;
        if (!line.is_closed || line.inset_idx != 0)
            continue;
        for (size_t j = i + 1; j < ordered.size(); ++j)
            if (ordered[j].extrusion.is_closed
                && ordered[j].extrusion.inset_idx > 0
                && beads_touch(line, ordered[j].extrusion))
            {
                UNSCOPED_INFO(
                    "external perimeter at "
                    << to_mm(line.junctions.front().p).transpose()
                    << " comes before an inner perimeter it touches"
                );
                ++count;
                break;
            }
    }
    return count;
}

// Whether the order holds each extrusion of the input exactly once, open ones in either direction.
bool same_extrusions(
    const Arachne::Perimeters& perimeters,
    const Arachne::PerimeterOrder::PerimeterExtrusions& ordered
)
{
    using Key         = std::tuple<size_t, bool, std::vector<std::pair<coord_t, coord_t>>>;
    const auto key_of = [](const Arachne::ExtrusionLine& line)
    {
        std::vector<std::pair<coord_t, coord_t>> points;
        for (const Arachne::ExtrusionJunction& j : line.junctions)
            points.emplace_back(j.p.x(), j.p.y());
        if (!line.is_closed) {
            std::vector<std::pair<coord_t, coord_t>> reversed(points.rbegin(), points.rend());
            points = std::min(points, reversed);
        }
        return Key{line.inset_idx, line.is_closed, std::move(points)};
    };
    std::vector<Key> in, out;
    for (const Arachne::Perimeter& perimeter : perimeters)
        for (const Arachne::ExtrusionLine& line : perimeter)
            in.emplace_back(key_of(line));
    for (const Arachne::PerimeterOrder::PerimeterExtrusion& e : ordered)
        out.emplace_back(key_of(e.extrusion));
    std::sort(in.begin(), in.end());
    std::sort(out.begin(), out.end());
    return in == out;
}

// Where in the order the first extrusion satisfying the predicate is.
template <typename Predicate>
size_t
position_of(const Arachne::PerimeterOrder::PerimeterExtrusions& ordered, Predicate&& predicate)
{
    return std::find_if(
               ordered.begin(),
               ordered.end(),
               [&predicate](const auto& e) { return predicate(e.extrusion); }
           )
        - ordered.begin();
}

} // namespace

// GitHub issue #161 (upstream prusa3d/PrusaSlicer#11395): in a ring about three beads wide, the inner perimeters of the
// contour and of the hole merge into one loop, grouped with the contour. The groups of the holes were printed first,
// so the external perimeter of the hole came before the inner perimeter it lies against. Every external perimeter
// must come after the inner perimeters beside it when the inner perimeters go first.
TEST_CASE(
    "Arachne - #161 - The external perimeter of a ring three beads wide comes after the inner one",
    "[Arachne][ArachneOrderE17]"
)
{
    const double wall     = GENERATE(1.2, 1.4, 1.6);
    const ExPolygons ring = diff_ex(
        Polygons{circle_polygon(Vec2d(0., 0.), 8.)},
        Polygons{circle_polygon(Vec2d(0., 0.), 8. - wall)}
    );
    const Arachne::Perimeters walls = arachne_walls(ring, 3);
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
        Arachne::PerimeterOrder::ordered_perimeter_extrusions(walls, false);
    CAPTURE(wall);
    REQUIRE(count_closed_inner(ordered) > 0);
    CHECK(same_extrusions(walls, ordered));
    CHECK(external_perimeters_before_touched_inner(ordered) == 0);
}

// The same with two holes close enough that their inner perimeters merge into one loop around both: neither external
// perimeter of the holes may come before that loop (#159, #161).
TEST_CASE(
    "Arachne - #159 - The external perimeters of two holes come after their merged inner perimeter",
    "[Arachne][ArachneOrderE17]"
)
{
    const double gap  = GENERATE(1.0, 1.2, 1.4, 1.6);
    const double side = GENERATE(-1., 1.);
    const Vec2d centre(side * 20., 0.);
    const double r = 2.5;
    const Polygon plate{
        Point(scaled<coord_t>(centre.x() - 12.), scaled<coord_t>(-7.)),
        Point(scaled<coord_t>(centre.x() + 12.), scaled<coord_t>(-7.)),
        Point(scaled<coord_t>(centre.x() + 12.), scaled<coord_t>(7.)),
        Point(scaled<coord_t>(centre.x() - 12.), scaled<coord_t>(7.))
    };
    const ExPolygons region = diff_ex(
        Polygons{plate},
        Polygons{
            circle_polygon(centre - Vec2d(r + gap / 2., 0.), r),
            circle_polygon(centre + Vec2d(r + gap / 2., 0.), r)
        }
    );
    const Arachne::Perimeters walls = arachne_walls(region, 2);
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
        Arachne::PerimeterOrder::ordered_perimeter_extrusions(walls, false);
    CAPTURE(gap, side);
    REQUIRE(count_closed_inner(ordered) > 0);
    CHECK(same_extrusions(walls, ordered));
    CHECK(external_perimeters_before_touched_inner(ordered) == 0);
}

// The ordering on its own: a contour, a hole and one inner loop between them. Inner perimeters first, the inner loop
// goes first; external perimeters first, the order of the loops is the one it was.
TEST_CASE("Arachne - #161 - The loops of a ring of three beads", "[Arachne][ArachneOrderE17]")
{
    const Arachne::Perimeters perimeters{
        {square_around(Vec2d(0., 0.), 3., 0)},
        {square_around(Vec2d(0., 0.), 2.6, 1)},
        {square_around(Vec2d(0., 0.), 2.2, 0, true)}
    };
    const auto is_hole = [](const Arachne::ExtrusionLine& e)
    { return e.inset_idx == 0 && !e.is_contour(); };
    const auto is_contour = [](const Arachne::ExtrusionLine& e)
    { return e.inset_idx == 0 && e.is_contour(); };
    const auto is_inner = [](const Arachne::ExtrusionLine& e) { return e.inset_idx == 1; };

    SECTION("inner perimeters first")
    {
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
            Arachne::PerimeterOrder::ordered_perimeter_extrusions(perimeters, false);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        CHECK(position_of(ordered, is_inner) == 0);
    }
    SECTION("external perimeters first")
    {
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
            Arachne::PerimeterOrder::ordered_perimeter_extrusions(perimeters, true);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        // The holes first, then each contour before its inner perimeters, as before.
        CHECK(position_of(ordered, is_hole) == 0);
        CHECK(position_of(ordered, is_contour) == 1);
        CHECK(position_of(ordered, is_inner) == 2);
    }
}

// With a single perimeter there is nothing to wait for: the loops keep their order, the holes first.
TEST_CASE("Arachne - #161 - A single perimeter keeps its order", "[Arachne][ArachneOrderE17]")
{
    const bool external_perimeters_first = GENERATE(false, true);
    const Arachne::Perimeters perimeters{
        {square_around(Vec2d(0., 0.), 10., 0),
         square_around(Vec2d(-5., 0.), 2., 0, true),
         square_around(Vec2d(5., 0.), 2., 0, true)}
    };
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
        ordered_perimeter_extrusions(perimeters, external_perimeters_first);
    REQUIRE(ordered.size() == 3);
    CHECK(same_extrusions(perimeters, ordered));
    CAPTURE(external_perimeters_first);
    CHECK(!ordered[0].extrusion.is_contour());
    CHECK(!ordered[1].extrusion.is_contour());
    CHECK(ordered[2].extrusion.is_contour());
    // The hole that starts nearer to the origin, where the ordering starts, first.
    CHECK(to_mm(ordered[0].extrusion.junctions.front().p).x() > 0.);
}

namespace {

// An open extrusion through the given points in mm.
Arachne::ExtrusionLine
open_line(const std::vector<Vec2d>& points, const size_t inset_idx, const double width)
{
    Arachne::ExtrusionLine line(inset_idx, true, false);
    for (const Vec2d& p : points)
        line.junctions.emplace_back(
            Point(scaled<coord_t>(p.x()), scaled<coord_t>(p.y())),
            scaled<coord_t>(width),
            coord_t(inset_idx)
        );
    return line;
}

// The open extrusions, of any length, that are ordered before a closed extrusion they touch.
size_t
open_extrusions_before_touched_closed(const Arachne::PerimeterOrder::PerimeterExtrusions& ordered)
{
    size_t count = 0;
    for (size_t i = 0; i < ordered.size(); ++i) {
        const Arachne::ExtrusionLine& line = ordered[i].extrusion;
        if (line.is_closed)
            continue;
        for (size_t j = i + 1; j < ordered.size(); ++j)
            if (ordered[j].extrusion.is_closed && beads_touch(line, ordered[j].extrusion)) {
                UNSCOPED_INFO(
                    "open line of "
                    << length_mm(line)
                    << " mm at "
                    << to_mm(line.junctions.front().p).transpose()
                    << " comes before a closed line it touches (inset "
                    << ordered[j].extrusion.inset_idx
                    << ")"
                );
                ++count;
                break;
            }
    }
    return count;
}

// The open extrusions that start on an end touching nothing printed before them while their other end does.
size_t
open_extrusions_starting_on_free_end(const Arachne::PerimeterOrder::PerimeterExtrusions& ordered)
{
    size_t count = 0;
    for (size_t i = 0; i < ordered.size(); ++i) {
        const Arachne::ExtrusionLine& line = ordered[i].extrusion;
        if (line.is_closed)
            continue;
        const auto end_held = [&ordered, i, &line](const Arachne::ExtrusionJunction& end)
        {
            Arachne::ExtrusionLine point(line.inset_idx, line.is_odd, false);
            point.junctions = {end, end};
            for (size_t j = 0; j < i; ++j)
                if (beads_touch(point, ordered[j].extrusion))
                    return true;
            return false;
        };
        if (!end_held(line.junctions.front()) && end_held(line.junctions.back())) {
            UNSCOPED_INFO(
                "open line of "
                << length_mm(line)
                << " mm starts on its free end at "
                << to_mm(line.junctions.front().p).transpose()
            );
            ++count;
        }
    }
    return count;
}

bool starts_near(const Arachne::ExtrusionLine& line, const Vec2d& p)
{
    return (to_mm(line.junctions.front().p) - p).norm() < 0.001;
}

} // namespace

// GitHub issue #158 (upstream prusa3d/PrusaSlicer#11101): a strip one bead wide between two posts is an open line. It
// was printed first, before either post, with both of its ends in the air. It must come after the loops of both posts.
TEST_CASE(
    "Arachne - #158 - An open line between two posts comes after the loops of both",
    "[Arachne][ArachneOrderE17]"
)
{
    const bool external_perimeters_first = GENERATE(false, true);
    const Arachne::Perimeters perimeters{
        {square_around(Vec2d(-15., 0.), 3., 0, false, 0.68),
         square_around(Vec2d(15., 0.), 3., 0, false, 0.68)},
        {square_around(Vec2d(-15., 0.), 2.4, 1, false, 0.68),
         square_around(Vec2d(15., 0.), 2.4, 1, false, 0.68)},
        {open_line({Vec2d(-11.8, 0.), Vec2d(0., 0.), Vec2d(11.8, 0.)}, 0, 0.6)}
    };
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
        ordered_perimeter_extrusions(perimeters, external_perimeters_first);
    REQUIRE(ordered.size() == 5);
    CHECK(same_extrusions(perimeters, ordered));
    CAPTURE(external_perimeters_first);
    CHECK(open_extrusions_before_touched_closed(ordered) == 0);
    CHECK(open_extrusions_starting_on_free_end(ordered) == 0);
    // Held at both ends, it keeps its direction.
    const size_t line =
        position_of(ordered, [](const Arachne::ExtrusionLine& e) { return !e.is_closed; });
    REQUIRE(line < ordered.size());
    CHECK(starts_near(ordered[line].extrusion, Vec2d(-11.8, 0.)));
}

// An open line held at one end only, by the loop of a post, and listed from its free end: it comes after the loop and
// starts on the held end.
TEST_CASE(
    "Arachne - #158 - An open line held at one end starts on that end",
    "[Arachne][ArachneOrderE17]"
)
{
    const bool external_perimeters_first = GENERATE(false, true);
    const Arachne::Perimeters perimeters{
        {square_around(Vec2d(0., 0.), 3., 0, false, 0.68)},
        {square_around(Vec2d(0., 0.), 2.4, 1, false, 0.68)},
        {open_line({Vec2d(8., 0.), Vec2d(3.2, 0.)}, 0, 0.6)}
    };
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
        ordered_perimeter_extrusions(perimeters, external_perimeters_first);
    REQUIRE(ordered.size() == 3);
    CHECK(same_extrusions(perimeters, ordered));
    CAPTURE(external_perimeters_first);
    CHECK(open_extrusions_before_touched_closed(ordered) == 0);
    CHECK(open_extrusions_starting_on_free_end(ordered) == 0);
    const size_t line =
        position_of(ordered, [](const Arachne::ExtrusionLine& e) { return !e.is_closed; });
    REQUIRE(line < ordered.size());
    CHECK(starts_near(ordered[line].extrusion, Vec2d(3.2, 0.)));
}

// From the review of the #177 fix. A line shorter than 1 mm goes after every loop it touches, which [ArachneStubs177]
// checks; a 1.2 mm line goes after the loops of its own bead or deeper that it touches, but with the inner perimeters
// first not after a loop nearer to the outside, so it keeps its place there. A line touching nothing keeps its place.
TEST_CASE(
    "Arachne - #177 - Open lines come after the loops they rest on, the others stay",
    "[Arachne][ArachneOrderE17]"
)
{
    const bool external_perimeters_first = GENERATE(false, true);
    CAPTURE(external_perimeters_first);
    const auto is_open = [](const Arachne::ExtrusionLine& e) { return !e.is_closed; };

    SECTION("a 1.2 mm line touching a loop nearer to the outside keeps its place")
    {
        const Arachne::Perimeters perimeters{
            {square_loop(2.45, 0)},
            {square_loop(2., 1)},
            {open_line({Vec2d(-0.6, 1.55), Vec2d(0.6, 1.55)}, 2, 0.45)}
        };
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
            ordered_perimeter_extrusions(perimeters, external_perimeters_first);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        // Grouped with the external perimeter, deepest last when it goes first, deepest first otherwise.
        CHECK(position_of(ordered, is_open) == (external_perimeters_first ? 2 : 0));
    }
    SECTION("a 1.2 mm line touching a loop of its own bead goes after it")
    {
        const Arachne::Perimeters perimeters{
            {square_loop(2.45, 0)},
            {square_loop(2., 1)},
            {open_line({Vec2d(-0.6, 1.55), Vec2d(0.6, 1.55)}, 1, 0.45)}
        };
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
            ordered_perimeter_extrusions(perimeters, external_perimeters_first);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        CHECK(open_extrusions_before_touched_closed(ordered) == 0);
    }
    SECTION("a 1.2 mm line touching nothing keeps its place")
    {
        const Arachne::Perimeters perimeters{
            {square_loop(2.45, 0)},
            {square_loop(2., 1)},
            {open_line({Vec2d(-0.6, 0.), Vec2d(0.6, 0.)}, 2, 0.45)}
        };
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
            ordered_perimeter_extrusions(perimeters, external_perimeters_first);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        // Grouped with the external perimeter, deepest last when it goes first, deepest first otherwise.
        CHECK(position_of(ordered, is_open) == (external_perimeters_first ? 2 : 0));
        // Touching nothing, it keeps its direction too.
        CHECK(starts_near(ordered[position_of(ordered, is_open)].extrusion, Vec2d(-0.6, 0.)));
    }
    SECTION("an open external line touching only an inner loop")
    {
        const Arachne::Perimeters perimeters{
            {square_loop(2.45, 0)},
            {square_loop(2., 1)},
            {open_line({Vec2d(-0.6, 1.55), Vec2d(0.6, 1.55)}, 0, 0.45)}
        };
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
            ordered_perimeter_extrusions(perimeters, external_perimeters_first);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        if (external_perimeters_first) {
            // The inner loop comes after the external perimeters: the line does not wait for it and stays first.
            CHECK(position_of(ordered, is_open) == 0);
        } else {
            CHECK(open_extrusions_before_touched_closed(ordered) == 0);
        }
    }
    SECTION("a stub touching nothing keeps its place")
    {
        const Arachne::Perimeters perimeters{
            {square_loop(2.45, 0)},
            {square_loop(2., 1)},
            {open_line({Vec2d(-0.15, 0.), Vec2d(0.15, 0.)}, 2, 0.45)}
        };
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
            ordered_perimeter_extrusions(perimeters, external_perimeters_first);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        CHECK(position_of(ordered, is_open) == (external_perimeters_first ? 2 : 0));
    }
    SECTION("a stub touching the loops of two islands goes after the later one")
    {
        // Two islands 0.4 mm apart, and a stub across the gap between them.
        const Arachne::Perimeters perimeters{
            {square_around(Vec2d(-2.2, 0.), 2., 0), square_around(Vec2d(2.2, 0.), 2., 0)},
            {open_line({Vec2d(-0.3, 0.), Vec2d(0.3, 0.)}, 0, 0.45)}
        };
        const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
            ordered_perimeter_extrusions(perimeters, external_perimeters_first);
        REQUIRE(ordered.size() == 3);
        CHECK(same_extrusions(perimeters, ordered));
        CHECK(position_of(ordered, is_open) == 2);
    }
}

// An open external line across the gap between a ring of three beads and another island touches the loops of two
// groups: it comes after both, and the inner loop of the ring still goes before the external perimeters beside it.
TEST_CASE(
    "Arachne - #158 - An open line touching the loops of two groups",
    "[Arachne][ArachneOrderE17]"
)
{
    const bool external_perimeters_first = GENERATE(false, true);
    const Arachne::Perimeters perimeters{
        {square_around(Vec2d(0., 0.), 3., 0),
         square_around(Vec2d(0., 0.), 2.2, 0, true),
         square_around(Vec2d(6.45, 0.), 3., 0)},
        {square_around(Vec2d(0., 0.), 2.6, 1)},
        {open_line({Vec2d(3.225, -0.6), Vec2d(3.225, 0.6)}, 0, 0.45)}
    };
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered = Arachne::PerimeterOrder::
        ordered_perimeter_extrusions(perimeters, external_perimeters_first);
    CAPTURE(external_perimeters_first);
    REQUIRE(ordered.size() == 5);
    CHECK(same_extrusions(perimeters, ordered));
    CHECK(open_extrusions_before_touched_closed(ordered) == 0);
    if (!external_perimeters_first)
        CHECK(external_perimeters_before_touched_inner(ordered) == 0);
}

// The ordering of a big layer: a plate with a 40 x 40 grid of holes, each with an external and an inner perimeter and
// a short open line beside it, and a long open thin wall winding through the grid. Not run by default; it prints the
// time so that it can be compared with master.
TEST_CASE(
    "Arachne - E17 - Ordering of a layer with 1600 holes",
    "[.][Benchmark][ArachneOrderE17Benchmark]"
)
{
    Arachne::Perimeters perimeters(3);
    perimeters[0].emplace_back(square_around(Vec2d(100., 100.), 101., 0));
    perimeters[1].emplace_back(square_around(Vec2d(100., 100.), 100.55, 1));
    for (int i = 0; i < 40; ++i)
        for (int j = 0; j < 40; ++j) {
            const Vec2d centre(5. * i + 2.5, 5. * j + 2.5);
            perimeters[0].emplace_back(square_around(centre, 1., 0, true));
            perimeters[1].emplace_back(square_around(centre, 1.45, 1, true));
            perimeters[2].emplace_back(
                open_line({centre + Vec2d(1.9, -0.2), centre + Vec2d(1.9, 0.2)}, 2, 0.45)
            );
        }
    // An open thin wall of 3900 junctions winding between the columns of holes.
    std::vector<Vec2d> wall;
    for (int k = 1; k < 40; ++k)
        for (int n = 0; n < 100; ++n)
            wall.emplace_back(5. * k, k % 2 ? 0.5 + 2. * n : 198.5 - 2. * n);
    perimeters[0].emplace_back(open_line(wall, 0, 0.45));
    const auto start = std::chrono::steady_clock::now();
    const Arachne::PerimeterOrder::PerimeterExtrusions ordered =
        Arachne::PerimeterOrder::ordered_perimeter_extrusions(perimeters, false);
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    WARN("ordered " << ordered.size() << " extrusions in " << seconds << " s");
    CHECK(ordered.size() == 3 + 3 * 1600);
}

// Clipper 6.4.2 reverses a horizontal edge at the start of a bound of an open path (ClipperBase::ProcessBound calls
// ReverseHorizontal), and the output keeps the reversed order: here the first two points of a path that lies inside
// the clip come out swapped. PerimeterGenerator clips the Arachne lines so that this does not happen (#175). If this
// fails, Clipper has changed: see #996.
TEST_CASE("Arachne - #175 - Clipper swaps the first two points of an open path starting with a horizontal edge", "[Arachne][ArachneFoldBack175Clipper]")
{
    const ClipperLib_Z::Path subject{{-10, 0, 1}, {0, 0, 1}, {2, -5, 1}, {0, 20, 1}};
    const ClipperLib_Z::Path clip{{-1000, -1000, 0}, {1000, -1000, 0}, {1000, 1000, 0}, {-1000, 1000, 0}};
    ClipperLib_Z::Clipper    clipper;
    clipper.AddPath(subject, ClipperLib_Z::ptSubject, false);
    clipper.AddPath(clip, ClipperLib_Z::ptClip, true);
    ClipperLib_Z::PolyTree polytree;
    clipper.Execute(ClipperLib_Z::ctIntersection, polytree, ClipperLib_Z::pftNonZero, ClipperLib_Z::pftNonZero);
    ClipperLib_Z::Paths paths;
    ClipperLib_Z::PolyTreeToPaths(std::move(polytree), paths);
    REQUIRE(paths.size() == 1);
    const ClipperLib_Z::Path swapped{subject[1], subject[0], subject[2], subject[3]};
    CHECK(paths.front() == swapped);
}

namespace {
ClipperLib_Z::IntPoint z_point(const double x, const double y, const double width = 0.)
{
    return {ClipperLib_Z::cInt(scaled<coord_t>(x)), ClipperLib_Z::cInt(scaled<coord_t>(y)), ClipperLib_Z::cInt(scaled<coord_t>(width))};
}
ClipperLib_Z::Path z_rectangle(const double min_x, const double min_y, const double max_x, const double max_y)
{
    return {z_point(min_x, min_y), z_point(max_x, min_y), z_point(max_x, max_y), z_point(min_x, max_y)};
}
// Whether the clipped paths are the expected paths, each in either direction, the points within one unit in x and y.
bool same_paths(const ClipperLib_Z::Paths &paths, const ClipperLib_Z::Paths &expected)
{
    if (paths.size() != expected.size())
        return false;
    std::vector<bool> used(expected.size(), false);
    for (const ClipperLib_Z::Path &path : paths) {
        bool found = false;
        for (size_t i = 0; i < expected.size() && ! found; ++i) {
            if (used[i] || expected[i].size() != path.size())
                continue;
            for (const bool reversed : {false, true}) {
                bool same = true;
                for (size_t j = 0; j < path.size() && same; ++j) {
                    const ClipperLib_Z::IntPoint &e = expected[i][reversed ? path.size() - 1 - j : j];
                    same = std::abs(int64_t(path[j].x()) - e.x()) <= 1 && std::abs(int64_t(path[j].y()) - e.y()) <= 1;
                }
                if (same) {
                    found = used[i] = true;
                    break;
                }
            }
        }
        if (! found)
            return false;
    }
    return true;
}
std::string to_string(const ClipperLib_Z::Paths &paths)
{
    std::ostringstream out;
    for (const ClipperLib_Z::Path &path : paths) {
        out << "{";
        for (const ClipperLib_Z::IntPoint &pt : path)
            out << " (" << unscaled(pt.x()) << ", " << unscaled(pt.y()) << ")";
        out << " } ";
    }
    return out.str();
}
} // namespace

namespace {
// The path as given or reversed: a horizontal first edge then becomes a horizontal last edge. The expected paths need not
// be reversed, as same_paths() takes either direction.
ClipperLib_Z::Path oriented(ClipperLib_Z::Path path, const bool reversed)
{
    if (reversed)
        std::reverse(path.begin(), path.end());
    return path;
}
} // namespace

// The open path (-10, 0) (0, 0) (2, -5) (0, 20) in mm starts with a horizontal edge. Clipped as it is, Clipper returns
// its first two points swapped when the whole path is kept. When a clip cuts its first edge, the intersection comes
// out as the rest of the path without the point (0, 0) plus a separate piece over the same stretch, and the
// difference as a piece that goes out to the tip and back. Reversed, its last edge is horizontal, with the same result.
// The chamfered path (0, 0) (4, 0) (4, -2) (3, -1) (0, -1) (-2, 1) starts with a horizontal edge and ends with an edge
// at -45 degrees, so only the shear with k = -1 leaves both end edges non-horizontal. Clipper alone swaps its first two
// points; when a clip cuts its first edge, the difference comes out with that whole edge, out and back, and the
// intersection in two pieces.
TEST_CASE("Arachne - #175 - An open path with a horizontal end edge keeps its order when clipped", "[Arachne][ArachneFoldBack175Clip]")
{
    using PerimeterGenerator::detail::clip_extrusion;
    const ClipperLib_Z::Path tip{z_point(-10, 0, 0.4), z_point(0, 0, 0.5), z_point(2, -5, 0.5), z_point(0, 20, 0.5)};
    const ClipperLib_Z::Path chamfer{z_point(0, 0, 0.45), z_point(4, 0, 0.45), z_point(4, -2, 0.45), z_point(3, -1, 0.45), z_point(0, -1, 0.45), z_point(-2, 1, 0.45)};
    const bool reversed = GENERATE(false, true);
    CAPTURE(reversed);

    SECTION("The whole path is kept")
    {
        const bool                is_chamfer = GENERATE(false, true);
        const ClipperLib_Z::Path  subject    = oriented(is_chamfer ? chamfer : tip, reversed);
        const ClipperLib_Z::Paths clip{z_rectangle(-100, -100, 100, 100)};
        const ClipperLib_Z::Paths inside = clip_extrusion(subject, clip, ClipperLib_Z::ctIntersection);
        CAPTURE(is_chamfer, to_string(inside));
        CHECK(same_paths(inside, {subject}));
        CHECK(clip_extrusion(subject, clip, ClipperLib_Z::ctDifference).empty());
    }
    SECTION("The tip of the path overhangs")
    {
        const double              cut = GENERATE(-9., -7., -5., -2.);
        const ClipperLib_Z::Paths clip{z_rectangle(cut, -100, 100, 100)};
        const ClipperLib_Z::Path  subject = oriented(tip, reversed);
        const ClipperLib_Z::Paths inside  = clip_extrusion(subject, clip, ClipperLib_Z::ctIntersection);
        const ClipperLib_Z::Paths outside = clip_extrusion(subject, clip, ClipperLib_Z::ctDifference);
        CAPTURE(cut, to_string(inside), to_string(outside));
        CHECK(same_paths(inside, {{z_point(cut, 0), z_point(0, 0), z_point(2, -5), z_point(0, 20)}}));
        CHECK(same_paths(outside, {{z_point(cut, 0), z_point(-10, 0)}}));
        // The width at the cut is interpolated along the first edge, from 0.4 mm at the tip to 0.5 mm. It is close, not
        // exact: ZFillFunction is called with the Z of the crossing point at zero, so its distance to the start of the
        // edge includes the width there. On this edge, that is off by up to 0.0003 mm (0.0006 mm without the shear).
        const double width = 0.4 + 0.1 * (cut + 10.) / 10.;
        for (const ClipperLib_Z::Paths *paths : {&inside, &outside})
            for (const ClipperLib_Z::Path &path : *paths)
                for (const ClipperLib_Z::IntPoint &pt : path)
                    if (pt.x() == scaled<coord_t>(cut))
                        CHECK(std::abs(unscaled(pt.z()) - width) < 1e-3);
    }
    SECTION("The chamfered path is cut on its horizontal edge")
    {
        const double              cut = GENERATE(0.5, 1.5, 2.5);
        const ClipperLib_Z::Paths clip{z_rectangle(cut, -100, 100, 100)};
        const ClipperLib_Z::Path  subject = oriented(chamfer, reversed);
        const ClipperLib_Z::Paths inside  = clip_extrusion(subject, clip, ClipperLib_Z::ctIntersection);
        const ClipperLib_Z::Paths outside = clip_extrusion(subject, clip, ClipperLib_Z::ctDifference);
        CAPTURE(cut, to_string(inside), to_string(outside));
        CHECK(same_paths(inside, {{z_point(cut, 0), z_point(4, 0), z_point(4, -2), z_point(3, -1), z_point(cut, -1)}}));
        CHECK(same_paths(outside, {{z_point(0, 0), z_point(cut, 0)}, {z_point(cut, -1), z_point(0, -1), z_point(-2, 1)}}));
    }
}

// A path that runs out and back along a straight line, then turns, keeps its return leg.
TEST_CASE("Arachne - #175 - An open path running back along itself keeps its return leg", "[Arachne][ArachneFoldBack175Clip]")
{
    const bool reversed = GENERATE(false, true);
    const ClipperLib_Z::Path  subject = oriented({z_point(0, 0, 0.5), z_point(10, 0, 0.5), z_point(5, 0, 0.5), z_point(5, 5, 0.5)}, reversed);
    const ClipperLib_Z::Paths clip{z_rectangle(3, -100, 100, 100)};
    const ClipperLib_Z::Paths inside  = PerimeterGenerator::detail::clip_extrusion(subject, clip, ClipperLib_Z::ctIntersection);
    const ClipperLib_Z::Paths outside = PerimeterGenerator::detail::clip_extrusion(subject, clip, ClipperLib_Z::ctDifference);
    CAPTURE(reversed, to_string(inside), to_string(outside));
    CHECK(same_paths(inside, {{z_point(3, 0), z_point(10, 0), z_point(5, 0), z_point(5, 5)}}));
    CHECK(same_paths(outside, {{z_point(0, 0), z_point(3, 0)}}));
}

// Near the limit of Clipper's coordinates the clipping is done as before, without the shear, which would take the
// clip out of range: the result must still lie on the path.
TEST_CASE("Arachne - #175 - An open path near the limit of the coordinates is clipped on the path", "[Arachne][ArachneFoldBack175Clip]")
{
    using ClipperLib_Z::cInt;
    const auto               pt = [](const int64_t x, const int64_t y, const int64_t z) { return ClipperLib_Z::IntPoint(cInt(x), cInt(y), cInt(z)); };
    const int64_t            x0 = 1'000'000'000;
    const bool               reversed = GENERATE(false, true);
    const ClipperLib_Z::Path subject  = oriented({pt(x0, 0, 500000), pt(x0 + 10'000'000, 0, 500000), pt(x0 + 12'000'000, -5'000'000, 500000), pt(x0 + 10'000'000, 20'000'000, 500000)}, reversed);
    const ClipperLib_Z::Paths clip{{pt(-1'000'000'000, -1'000'000'000, 0), pt(1'050'000'000, -1'000'000'000, 0), pt(1'050'000'000, 1'000'000'000, 0), pt(-1'000'000'000, 1'000'000'000, 0)}};
    const ClipperLib_Z::Paths inside = PerimeterGenerator::detail::clip_extrusion(subject, clip, ClipperLib_Z::ctIntersection);
    CAPTURE(reversed, to_string(inside));
    REQUIRE(inside.size() == 1);
    REQUIRE(inside.front().size() == subject.size());
    for (const ClipperLib_Z::IntPoint &p : inside.front())
        CHECK(std::find_if(subject.begin(), subject.end(), [&p](const ClipperLib_Z::IntPoint &s) { return s.x() == p.x() && s.y() == p.y(); }) != subject.end());
}

namespace {
// GitHub issue #175 (upstream prusa3d/PrusaSlicer#14742): a curved wall about three beads thick, with a 0 degree fin
// at each end. The arc runs below the fins; the right fin sits `right_fin_rise` mm higher than the left one. Mirrored
// in x and y, the open middle line of the wall starts or ends with a horizontal edge in each direction.
ExPolygons omega_plate(const double right_fin_rise, const int mirror_x, const int mirror_y, const double fin_length = 8.6)
{
    constexpr double radius = 10., half_width = 0.6;
    Polyline         centreline;
    const auto       add = [&centreline, mirror_x, mirror_y](const double x, const double y) {
        centreline.points.emplace_back(scaled<coord_t>(mirror_x * x), scaled<coord_t>(mirror_y * y));
    };
    add(-radius - fin_length, 0.);
    add(-radius, 0.);
    for (int angle = 185; angle <= 355; angle += 5)
        add(radius * std::cos(angle * M_PI / 180.), radius * std::sin(angle * M_PI / 180.));
    add(radius, 0.);
    add(radius, right_fin_rise);
    add(radius + fin_length, right_fin_rise);
    return union_ex(offset(centreline, scaled<float>(half_width), ClipperLib::jtMiter, 3., ClipperLib::etOpenButt));
}

// The length of the segments of a polyline that run back over an earlier segment of it: antiparallel (cos < -0.98),
// with the midpoint within 0.15 mm of that segment.
double foldback_length(const Polyline &polyline)
{
    double total = 0.;
    for (size_t j = 1; j < polyline.size(); ++j) {
        const Vec2d  a = unscaled(polyline.points[j - 1]), b = unscaled(polyline.points[j]), mid = (a + b) / 2.;
        const double length = (b - a).norm();
        if (length < EPSILON)
            continue;
        for (size_t k = 1; k < j; ++k) {
            const Vec2d  c = unscaled(polyline.points[k - 1]), d = unscaled(polyline.points[k]);
            const double other_length = (d - c).norm();
            if (other_length < EPSILON || (b - a).dot(d - c) / (length * other_length) >= -0.98)
                continue;
            const double t = std::clamp((mid - c).dot(d - c) / (other_length * other_length), 0., 1.);
            if ((c + t * (d - c) - mid).norm() < 0.15) {
                total += length;
                break;
            }
        }
    }
    return total;
}

// The fold-back of the perimeters of the Ω plate on the second layer, on top of `lower`.
double omega_foldback(const ExPolygons &omega, const ExPolygons &lower)
{
    const PrintRegionConfigView config = get_region_config_view({});
    const Flow                  flow(0.45f, 0.2f, 0.4f);
    const Flow                  overhang_flow(0.4f, 0.4f, 0.4f);
    const PerimeterRegions      perimeter_regions;
    const PerimeterGenerator::Parameters params(0.2, 1, flow, flow, overhang_flow, flow, config, perimeter_regions, false);
    REQUIRE(config.get<std::vector<bool>>("overhangs").front());
    Polygons                  lower_slices_cache;
    ExtrusionEntityCollection loops, gap_fill;
    ExPolygons                fill;
    PerimeterGenerator::process_arachne(params, Surface(stInternal, omega.front()), &lower, nullptr, lower_slices_cache, loops, gap_fill, fill);
    const ExtrusionEntityCollection flat = loops.flatten();
    REQUIRE(! flat.entities.empty());
    double foldback = 0.;
    for (const ExtrusionEntity *entity : flat.entities)
        foldback += foldback_length(entity->as_polyline());
    return foldback;
}
} // namespace

TEST_CASE("Arachne - #175 - The open middle line of a wall with 0 degree fins does not fold back", "[Arachne][ArachneFoldBack175]")
{
    SECTION("The fins rest on the layer below")
    {
        // Every line is supported, and the overhangs are still detected.
        const int        mirror_x = GENERATE(1, -1);
        const int        mirror_y = GENERATE(1, -1);
        const ExPolygons omega    = omega_plate(1.5, mirror_x, mirror_y);
        REQUIRE(omega.size() == 1);
        CAPTURE(mirror_x, mirror_y);
        CHECK(omega_foldback(omega, omega) < 1.);
    }
    SECTION("The tips of the fins overhang the layer below")
    {
        const double     overhang = GENERATE(0.5, 1., 2., 3., 4., 5., 6., 7.);
        const ExPolygons omega    = omega_plate(1.5, 1, 1);
        const ExPolygons lower    = omega_plate(1.5, 1, 1, 8.6 - overhang);
        REQUIRE(omega.size() == 1);
        CAPTURE(overhang);
        CHECK(omega_foldback(omega, lower) < 1.);
    }
}

// The cost of clipping a closed line of n points, half of it over the layer below, as the overhang detection does
// (intersection and difference), against Clipper alone. The line starts with a horizontal edge, so it is clipped in the
// sheared frame.
TEST_CASE("Arachne - #175 - Clipping an open path with a horizontal first edge, benchmark", "[.][Benchmark][ArachneFoldBack175Benchmark]")
{
    for (const int n : {200, 1000, 2000, 5000, 20000}) {
        ClipperLib_Z::Path line;
        for (int i = 0; i <= n; ++i) {
            const double angle = M_PI / 2. - M_PI / n + 2. * M_PI * (i % n) / n;
            line.push_back(z_point(20. * std::cos(angle), 20. * std::sin(angle), 0.45));
        }
        line[1].y() = line[0].y();
        line.back() = line.front();
        const ClipperLib_Z::Paths clip{z_rectangle(0, -30, 30, 30)};
        const auto clipper_alone = [&line, &clip](const ClipperLib_Z::ClipType type) {
            ClipperLib_Z::Clipper clipper;
            clipper.ZFillFunction([](const ClipperLib_Z::IntPoint &, const ClipperLib_Z::IntPoint &, const ClipperLib_Z::IntPoint &,
                                     const ClipperLib_Z::IntPoint &, ClipperLib_Z::IntPoint &pt) { pt.z() = 1; });
            clipper.AddPath(line, ClipperLib_Z::ptSubject, false);
            clipper.AddPaths(clip, ClipperLib_Z::ptClip, true);
            ClipperLib_Z::PolyTree polytree;
            clipper.Execute(type, polytree, ClipperLib_Z::pftNonZero, ClipperLib_Z::pftNonZero);
            ClipperLib_Z::Paths paths;
            ClipperLib_Z::PolyTreeToPaths(std::move(polytree), paths);
            return paths;
        };
        const int  repeats = std::max(5, 200000 / n);
        size_t     count   = 0;
        const auto time    = [repeats, &count](const auto &clip_both) {
            const auto start = std::chrono::steady_clock::now();
            for (int r = 0; r < repeats; ++r)
                count += clip_both();
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / repeats;
        };
        const double alone = time([&] { return clipper_alone(ClipperLib_Z::ctIntersection).size() + clipper_alone(ClipperLib_Z::ctDifference).size(); });
        const double head  = time([&] {
            return PerimeterGenerator::detail::clip_extrusion(line, clip, ClipperLib_Z::ctIntersection).size() +
                PerimeterGenerator::detail::clip_extrusion(line, clip, ClipperLib_Z::ctDifference).size();
        });
        WARN(n << " points: Clipper alone " << alone << " ms, clip_extrusion " << head << " ms per line");
        CHECK(count > 0);
    }
}
