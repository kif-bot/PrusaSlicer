#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/TestUtils/HwConfigUtils.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/SlicingInput.hpp"
#include "libslic3r/Surface.hpp"

using namespace Slic3r;

namespace {

// Two perimeters, as the Prusa profiles have, and the given infill density.
PrintRegionConfigView get_region_config_view(const Domain::Percentage fill_density)
{
    Domain::ConfigPackFDM config_pack;
    config_pack.print.items.opt("perimeters").set(2);
    config_pack.print.items.opt("fill_density").set(fill_density);
    const auto full_config{*prepare_slicing_input(config_pack, {}, Test::create_dummy_hw_config())};

    const Domain::ObjectSettings object_settings{};
    const Domain::VolumeSettings volume_settings{};
    PrintRegionConfigView        result{
        full_config,
        Domain::PartialConfig{{object_settings}, full_config->hw_config()},
        {Domain::PartialConfig{{volume_settings}, full_config->hw_config()}}};
    result.finalize();
    return result;
}

struct ClassicPerimeters
{
    ExtrusionEntityCollection loops;
    ExtrusionEntityCollection gap_fill;
    ExPolygons                fill_expolygons;
};

// The Classic perimeters of a single region, as Layer::make_perimeters() generates them when no other region
// shares the slice: with an empty list of perimeter regions.
ClassicPerimeters classic_perimeters(const ExPolygon &slice, const PrintRegionConfigView &config)
{
    // 0.45 mm wide lines, 0.2 mm high, 0.4 mm nozzle.
    const Flow             flow(0.45f, 0.2f, 0.4f);
    const PerimeterRegions perimeter_regions;
    const PerimeterGenerator::Parameters params(0.2, 1, flow, flow, flow, flow, config, perimeter_regions, false);

    ClassicPerimeters out;
    Polygons          lower_slices_polygons_cache;
    PerimeterGenerator::process_classic(
        params, Surface(stInternal, slice), nullptr, nullptr, lower_slices_polygons_cache, out.loops, out.gap_fill, out.fill_expolygons
    );
    return out;
}

// A wall 20 mm long and of the given width, in mm.
ExPolygon wall(const double width)
{
    constexpr double length = 20.;
    return ExPolygon{Polygon{
        Point(0, 0), Point(scaled<coord_t>(length), 0), Point(scaled<coord_t>(length), scaled<coord_t>(width)), Point(0, scaled<coord_t>(width))}};
}

} // namespace

// GitHub issue #879: 3.0 Classic printed no gap fill in walls of 1.75-2.05 mm, where 2.9.7 filled the gap
// between the two inner perimeters. That gap is found only by the extra pass after the last perimeter.
TEST_CASE("Classic perimeters - #879 - The gap in the middle of a narrow wall is filled", "[Perimeters][ClassicGapFill879]")
{
    const double                width  = GENERATE(1.75, 1.8, 1.9, 2.0, 2.05);
    const PrintRegionConfigView config = get_region_config_view(Domain::Percentage{15.});
    REQUIRE(config.get<std::vector<bool>>("gap_fill_enabled").front());
    REQUIRE(config.get<std::vector<int>>("perimeters").front() == 2);

    const ClassicPerimeters perimeters = classic_perimeters(wall(width), config);

    // The part of the wall that the perimeters leave empty.
    const ExPolygons gap = diff_ex(ExPolygons{wall(width)}, perimeters.loops.polygons_covered_by_width());
    REQUIRE(!gap.empty());
    const double gap_area    = Biz::Algorithms::ExPolygon::area(gap);
    const double filled_area = Biz::Algorithms::ExPolygon::area(intersection_ex(gap, perimeters.gap_fill.polygons_covered_by_width()));
    const double filled      = filled_area / gap_area;
    CAPTURE(width, perimeters.loops.flatten().entities.size(), perimeters.gap_fill.flatten().entities.size(), unscaled(unscaled(gap_area)), filled);
    CHECK(!perimeters.gap_fill.empty());
    CHECK(filled >= 0.5);
}

// Without infill, the gaps after the last perimeter are not looked for, as in 2.9.7.
TEST_CASE("Classic perimeters - #879 - Without infill the gap inside the last perimeter is not filled", "[Perimeters][ClassicGapFill879]")
{
    const PrintRegionConfigView config = get_region_config_view(Domain::Percentage{0.});
    REQUIRE(config.get<std::vector<Domain::Percentage>>("fill_density").front() == Domain::Percentage{0.});

    const ClassicPerimeters perimeters = classic_perimeters(wall(1.9), config);
    CAPTURE(perimeters.loops.flatten().entities.size());
    CHECK(perimeters.gap_fill.empty());
}
