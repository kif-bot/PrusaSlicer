#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <sstream>

#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Geometry/ConvexHull.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/SpeedRegions.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/SurfaceCollection.hpp"
#include "libslic3r/libslic3r.h"
#include "Slic3r/Biz/Algorithms/Line.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Biz/GCodeReader/GCodeReader.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"

#include "test_data.hpp"

using namespace Slic3r;
using Biz::GCodeReader::GCodeReader;
using Test::TestConfig;
using Domain::FullConfigFDM;
using Domain::ObjectSettings;
using Domain::VolumeSettings;
using Domain::FloatOrPercentage;
using Domain::Percentage;

SCENARIO("Perimeter nesting", "[Perimeters]")
{
    using namespace Slic3r::Biz;

    struct TestData {
        ExPolygons          expolygons;
        // expected number of loops
        int                 total;
        // expected number of external loops
        int                 external;
        // expected external perimeter
        std::vector<bool>   ext_order;
        // expected number of internal contour loops
        int                 cinternal;
        // expected number of ccw loops
        int                 ccw;
        // expected ccw/cw order
        std::vector<bool>   ccw_order;
        // expected nesting order
        std::vector<std::vector<int>> nesting;
    };

    TestConfig config;

    auto test = [&](const TestData &data, const TestConfig& config) {
        const auto full_config{std::make_shared<const FullConfigFDM>(config.get_full_config())};
        const ObjectSettings object_settings;
        const VolumeSettings volume_settings;
        const Domain::PartialConfig object_config{{object_settings}, full_config->hw_config()};
        const Domain::PartialConfig volume_config{{volume_settings}, full_config->hw_config()};
        PrintRegionConfigView region_config_view{full_config, object_config, {volume_config}};
        region_config_view.finalize();

        SurfaceCollection slices;
        slices.append(data.expolygons, stInternal);

        ExtrusionEntityCollection loops;
        ExtrusionEntityCollection gap_fill;
        ExPolygons                fill_expolygons;
        Flow                      flow(1., 1., 1.);
        PerimeterRegions          perimeter_regions;
        PerimeterGenerator::Parameters perimeter_generator_params(
            1., // layer height
            -1, // layer ID
            flow, flow, flow, flow,
            region_config_view,
            perimeter_regions,
            false); // spiral_vase
        Polygons lower_layer_polygons_cache;
        for (const Surface &surface : slices)
        // FIXME Lukas H.: Disable this test for Arachne because it is failing and needs more investigation.
//        if (config.perimeter_generator == Domain::PerimeterGeneratorType::Arachne)
//            PerimeterGenerator::process_arachne();
//        else
            PerimeterGenerator::process_classic(
                // input:
                perimeter_generator_params,
                surface,
                nullptr,
                nullptr,
                // cache:
                lower_layer_polygons_cache,
                // output:
                loops, gap_fill, fill_expolygons);

        THEN("expected number of collections") {
            REQUIRE(loops.entities.size() == data.expolygons.size());
        }        
        
        loops = loops.flatten();
        THEN("expected number of loops") {
            REQUIRE(loops.entities.size() == data.total);
        }
        THEN("expected number of external loops") {
            size_t num_external = std::count_if(loops.entities.begin(), loops.entities.end(), 
                [](const ExtrusionEntity *ee){ return ee->role() == ExtrusionRole::ExternalPerimeter; });
            REQUIRE(num_external == data.external);
        }
        THEN("expected external order") {
            std::vector<bool> ext_order;
            for (auto *ee : loops.entities)
                ext_order.emplace_back(ee->role() == ExtrusionRole::ExternalPerimeter);
            REQUIRE(ext_order == data.ext_order);
        }
        THEN("expected number of internal contour loops") {
            size_t cinternal = std::count_if(loops.entities.begin(), loops.entities.end(), 
                [](const ExtrusionEntity *ee){ return dynamic_cast<const ExtrusionLoop*>(ee)->loop_role() == elrContourInternalPerimeter; });
            REQUIRE(cinternal == data.cinternal);
        }
        THEN("expected number of ccw loops") {
            size_t ccw = std::count_if(loops.entities.begin(), loops.entities.end(), 
                [](const ExtrusionEntity *ee){ return Algorithms::Polygon::is_counter_clockwise(dynamic_cast<const ExtrusionLoop*>(ee)->polygon()); });
            REQUIRE(ccw == data.ccw);
        }
        THEN("expected ccw/cw order") {
            std::vector<bool> ccw_order;
            for (auto *ee : loops.entities)
                ccw_order.emplace_back(Algorithms::Polygon::is_counter_clockwise(dynamic_cast<const ExtrusionLoop*>(ee)->polygon()));
            REQUIRE(ccw_order == data.ccw_order);
        }
        THEN("expected nesting order") {
            for (const std::vector<int> &nesting : data.nesting) {
                for (size_t i = 1; i < nesting.size(); ++ i)
                    REQUIRE(Algorithms::Polygon::contains(dynamic_cast<const ExtrusionLoop*>(loops.entities[nesting[i - 1]])->polygon(), loops.entities[nesting[i]]->first_point()));
            }
        }
    };

    WHEN("Rectangle") {
        config.print.items.opt("perimeters").set(3);
        TestData data;
        data.expolygons  = { 
            ExPolygon{ Algorithms::Polygon::scaled({ {0,0}, {100,0}, {100,100}, {0,100} }) }
        };
        data.total       = 3;
        data.external    = 1;
        data.ext_order   = { false, false, true };
        data.cinternal   = 1;
        data.ccw         = 3;
        data.ccw_order   = { true, true, true };
        data.nesting     = { { 2, 1, 0 } };
        test(data, config);
    }
    WHEN("Rectangle with hole") {
        config.print.items.opt("perimeters").set(3);
        TestData data;
        data.expolygons  = { 
            ExPolygon{ Algorithms::Polygon::scaled({ {0,0}, {100,0}, {100,100}, {0,100} }),
                       Algorithms::Polygon::scaled({ {40,40}, {40,60}, {60,60}, {60,40} }) }
        };
        data.total       = 6;
        data.external    = 2;
        data.ext_order   = { false, false, true, false, false, true };
        data.cinternal   = 1;
        data.ccw         = 3;
        data.ccw_order   = { false, false, false, true, true, true };
        data.nesting     = { { 5, 4, 3, 0, 1, 2 } };
        test(data, config);
    }
    WHEN("Nested rectangles with holes") {
        config.print.items.opt("perimeters").set(3);
        TestData data;
        data.expolygons  = {
            ExPolygon{ Algorithms::Polygon::scaled({ {0,0}, {200,0}, {200,200}, {0,200} }),
                       Algorithms::Polygon::scaled({ {20,20}, {20,180}, {180,180}, {180,20} }) },
            ExPolygon{ Algorithms::Polygon::scaled({ {50,50}, {150,50}, {150,150}, {50,150} }),
                       Algorithms::Polygon::scaled({ {80,80}, {80,120}, {120,120}, {120,80} }) }
        };
        data.total       = 4*3;
        data.external    = 4;
        data.ext_order   = { false, false, true, false, false, true, false, false, true, false, false, true };
        data.cinternal   = 2;
        data.ccw         = 2*3;
        data.ccw_order   = { false, false, false, true, true, true, false, false, false, true, true, true };
        test(data, config);
    }
    WHEN("Rectangle with multiple holes") {
        config.print.items.opt("perimeters").set(2);
        TestData data;
        ExPolygon expoly{ Algorithms::Polygon::scaled({ {0,0}, {50,0}, {50,50}, {0,50} }) };
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,7.5},  {7.5,12.5},  {12.5,12.5}, {12.5,7.5}  }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,17.5}, {7.5,22.5},  {12.5,22.5}, {12.5,17.5} }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,27.5}, {7.5,32.5},  {12.5,32.5}, {12.5,27.5} }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {7.5,37.5}, {7.5,42.5},  {12.5,42.5}, {12.5,37.5} }));
        expoly.holes.emplace_back(Algorithms::Polygon::scaled({ {17.5,7.5}, {17.5,12.5}, {22.5,12.5}, {22.5,7.5}  }));
        data.expolygons  = { expoly };
        data.total       = 12;
        data.external    = 6;
        data.ext_order   = { false, true, false, true, false, true, false, true, false, true, false, true };
        data.cinternal   = 1;
        data.ccw         = 2;
        data.ccw_order   = { false, false, false, false, false, false, false, false, false, false, true, true };
        data.nesting     = { {0,1},{2,3},{4,5},{6,7},{8,9} };
        test(data, config);
    };
}

SCENARIO(
    "Classic perimeters around a hole that lost its ring of inner perimeters",
    "[Perimeters][ClassicOrderE17]"
)
{
    // The smallest distance between two polygons, scaled.
    const auto polygon_distance = [](const Polygon& a, const Polygon& b)
    {
        double distance = std::numeric_limits<double>::max();
        for (const auto& [from, to] : {std::pair{&a, &b}, std::pair{&b, &a}})
            for (const Line& line : Biz::Algorithms::Polygon::to_lines(*to))
                for (const Point& point : from->points)
                    distance = std::min(distance, Biz::Algorithms::Line::distance_to(line, point));
        return distance;
    };

    GIVEN("A 100 x 100 square with a 20 x 20 hole 2.5 mm from the edge, 3 perimeters 1 mm wide")
    {
        // The wall between the hole and the edge is too thin for the first inner perimeter on both
        // sides of it: the ring of inner perimeters around the hole breaks there, and the external
        // loop of the hole nests beside the inner perimeters of the outer contour.
        const Vec2d hole_origin =
            GENERATE(Vec2d(2.5, 2.5), Vec2d(77.5, 40.), Vec2d(40., 77.5), Vec2d(40., 2.5));
        const bool thin_walls     = GENERATE(false, true);
        const bool external_first = GENERATE(false, true);
        CAPTURE(hole_origin.x(), hole_origin.y(), thin_walls, external_first);

        TestConfig config;
        config.print.items.opt("perimeters").set(3);
        config.print.items.opt("thin_walls").set(thin_walls);
        config.print.items.opt("external_perimeters_first").set(external_first);
        const auto full_config{std::make_shared<const FullConfigFDM>(config.get_full_config())};
        const ObjectSettings object_settings;
        const VolumeSettings volume_settings;
        const Domain::PartialConfig object_config{{object_settings}, full_config->hw_config()};
        const Domain::PartialConfig volume_config{{volume_settings}, full_config->hw_config()};
        PrintRegionConfigView region_config_view{full_config, object_config, {volume_config}};
        region_config_view.finalize();

        const double x = hole_origin.x(), y = hole_origin.y();
        ExPolygon expolygon{
            Biz::Algorithms::Polygon::scaled({{0, 0}, {100, 0}, {100, 100}, {0, 100}}),
            Biz::Algorithms::Polygon::scaled({{x, y}, {x, y + 20}, {x + 20, y + 20}, {x + 20, y}})
        };
        SurfaceCollection slices;
        slices.append({expolygon}, stInternal);

        ExtrusionEntityCollection loops;
        ExtrusionEntityCollection gap_fill;
        ExPolygons fill_expolygons;
        Flow flow(1., 1., 1.);
        PerimeterRegions perimeter_regions;
        PerimeterGenerator::Parameters perimeter_generator_params(
            1., // layer height
            -1, // layer ID
            flow,
            flow,
            flow,
            flow,
            region_config_view,
            perimeter_regions,
            false // spiral_vase
        );
        Polygons lower_layer_polygons_cache;
        for (const Surface& surface : slices)
            PerimeterGenerator::process_classic(
                perimeter_generator_params,
                surface,
                nullptr,
                nullptr,
                lower_layer_polygons_cache,
                loops,
                gap_fill,
                fill_expolygons
            );
        loops = loops.flatten();

        std::vector<size_t> holes;
        for (size_t i = 0; i < loops.entities.size(); ++i)
            if (const auto* loop = dynamic_cast<const ExtrusionLoop*>(loops.entities[i]);
                loop != nullptr && loop->is_clockwise())
                holes.emplace_back(i);
        // The ring is broken: the hole has its external loop only.
        REQUIRE(holes.size() == 1);
        const size_t hole = holes.front();
        const Polygon hole_polygon =
            dynamic_cast<const ExtrusionLoop*>(loops.entities[hole])->polygon();
        REQUIRE(loops.entities[hole]->role() == ExtrusionRole::ExternalPerimeter);

        // The inner perimeters beside the external loop of the hole: within 1.5 widths of it.
        std::vector<size_t> beside;
        for (size_t i = 0; i < loops.entities.size(); ++i)
            if (loops.entities[i]->role() == ExtrusionRole::Perimeter
                && polygon_distance(
                       dynamic_cast<const ExtrusionLoop*>(loops.entities[i])->polygon(),
                       hole_polygon
                   ) < scaled(1.5))
                beside.emplace_back(i);
        REQUIRE(!beside.empty());

        if (external_first) {
            THEN("the external loop of the hole is printed before the inner perimeters beside it")
            {
                for (const size_t i : beside)
                    CHECK(hole < i);
            }
        } else {
            THEN("the inner perimeters beside the external loop of the hole are printed before it")
            {
                for (const size_t i : beside)
                    CHECK(i < hole);
            }
        }
    }

    GIVEN(
        "A sliced 40 x 40 x 1 mm plate with a hole 1.2 mm from the middle of each edge, Classic, 3 perimeters"
    )
    {
        // The wall between each hole and the edge is too thin for an inner perimeter,
        // so the ring of inner perimeters around each hole breaks there. Where the plate lies on
        // the bed, the order happened to be right before the fix too: this guards the G-code.
        const bool thin_walls = GENERATE(true, false);
        CAPTURE(thin_walls);

        // The holes, 8 x 8 mm: their minimum corners.
        const std::array<Vec2d, 4>
            holes{Vec2d{1.2, 16.}, Vec2d{30.8, 16.}, Vec2d{16., 1.2}, Vec2d{16., 30.8}};
        const auto in_hole = [&holes](const Vec2d& p)
        {
            return std::any_of(
                holes.begin(),
                holes.end(),
                [&p](const Vec2d& hole)
                {
                    return p.x() > hole.x()
                        && p.x() < hole.x() + 8.
                        && p.y() > hole.y()
                        && p.y() < hole.y() + 8.;
                }
            );
        };
        // The plate made of boxes on the grid of the hole edges, the holes left out.
        const std::array<double, 8> grid{0., 1.2, 9.2, 16., 24., 30.8, 38.8, 40.};
        indexed_triangle_set its;
        for (size_t i = 0; i + 1 < grid.size(); ++i)
            for (size_t j = 0; j + 1 < grid.size(); ++j)
                if (!in_hole(Vec2d{0.5 * (grid[i] + grid[i + 1]), 0.5 * (grid[j] + grid[j + 1])})) {
                    indexed_triangle_set box = Biz::Algorithms::TriangleMesh::
                        its_make_cube(grid[i + 1] - grid[i], grid[j + 1] - grid[j], 1.);
                    for (stl_vertex& vertex : box.vertices)
                        vertex += Vec3f{float(grid[i]), float(grid[j]), 0.f};
                    Domain::its_merge(its, std::move(box));
                }

        TestConfig config;
        config.print.items.opt("skirts").set(0);
        // A brim reverses the order of the perimeters on the first layer.
        config.print.items.opt("brim_width").set(0.);
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
        config.print.items.opt("perimeters").set(3);
        config.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Classic);
        config.print.items.opt("thin_walls").set(thin_walls);
        const std::string gcode =
            Slic3r::Test::slice({Domain::TriangleMesh{std::move(its)}}, config);

        // The extrusions of each layer: role and middle point, in the order of the G-code.
        std::map<double, std::vector<std::pair<std::string, Vec2d>>> layers;
        std::string role;
        GCodeReader parser;
        parser.parse_buffer(
            gcode,
            [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
            {
                if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                    role = std::string(comment.substr(5));
                else if (line.cmd_is("G1") && line.extruding(self) && line.dist_XY(self) > 0)
                    layers[self.z()].emplace_back(
                        role,
                        Vec2d{
                            0.5 * (self.x() + line.new_X(self)),
                            0.5 * (self.y() + line.new_Y(self))
                        }
                    );
            }
        );

        THEN(
            "on every layer, the inner perimeters beside each hole are printed before its external perimeter"
        )
        {
            size_t num_layers = 0;
            for (const auto& [z, extrusions] : layers) {
                // The plate's corner: its outer external perimeter runs half a width inside it.
                Vec2d
                    origin{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
                for (const auto& [extrusion_role, p] : extrusions)
                    if (extrusion_role == "External perimeter")
                        origin = origin.cwiseMin(p);
                if (origin.x() == std::numeric_limits<double>::max())
                    continue;
                ++num_layers;
                origin -= Vec2d{0.225, 0.225};
                for (const Vec2d& hole : holes) {
                    CAPTURE(z, hole.x(), hole.y());
                    size_t first_external = std::numeric_limits<size_t>::max();
                    size_t last_inner     = 0;
                    size_t num_inner      = 0;
                    for (size_t i = 0; i < extrusions.size(); ++i) {
                        const Vec2d p   = extrusions[i].second - origin;
                        const double dx = std::max({hole.x() - p.x(), 0., p.x() - hole.x() - 8.});
                        const double dy = std::max({hole.y() - p.y(), 0., p.y() - hole.y() - 8.});
                        // Distance from the edge of the hole, into the plate.
                        const double distance = std::hypot(dx, dy);
                        if (extrusions[i].first == "External perimeter" && distance < 0.45)
                            first_external = std::min(first_external, i);
                        else if (extrusions[i].first == "Perimeter"
                                 && distance > 0.45
                                 && distance < 1.)
                        {
                            last_inner = i;
                            ++num_inner;
                        }
                    }
                    REQUIRE(first_external != std::numeric_limits<size_t>::max());
                    REQUIRE(num_inner > 0);
                    CHECK(last_inner < first_external);
                }
            }
            CHECK(num_layers == 5);
        }
    }
}

SCENARIO("Perimeters", "[Perimeters]")
{
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("fill_density").set(Percentage{0.0});
    config.print.items.opt("perimeters").set(3);
    config.print.items.opt("top_solid_layers").set(0);
    config.print.items.opt("bottom_solid_layers").set(0);
    // to prevent speeds from being altered
    config.filament.at(0).items.opt("cooling").set(false);
    // to prevent speeds from being altered
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});

    WHEN("Bridging perimeters disabled") {
        std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::overhang }, config);

        THEN("all perimeters extruded ccw") {
            GCodeReader parser;
            bool        has_cw_loops = false;
            Polygon     current_loop;
            parser.parse_buffer(gcode, [&has_cw_loops, &current_loop](GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                if (line.extruding(self) && line.dist_XY(self) > 0) {
                    if (current_loop.empty())
                        current_loop.points.emplace_back(self.xy_scaled());
                    current_loop.points.emplace_back(line.new_XY_scaled(self));
                } else if (! line.cmd_is("M73")) {
                    // skips remaining time lines (M73)
                    if (! current_loop.empty() && Slic3r::Biz::Algorithms::Polygon::is_clockwise(current_loop))
                        has_cw_loops = true;
                    current_loop.clear();
                }
            });
            REQUIRE(! has_cw_loops);
        }
    }
    
    auto test = [&](Test::TestMesh model) {    
        // we test two copies to make sure ExtrusionLoop objects are not modified in-place (the second object would not detect cw loops and thus would calculate wrong)
        std::string gcode = Slic3r::Test::slice({ model, model }, config);
        GCodeReader parser;
        bool        has_cw_loops = false;
        bool        has_outwards_move = false;
        bool        starts_on_convex_point = false;
        // print_z => count of external loops
        std::map<coord_t, int> external_loops;
        Polygon     current_loop;
        const double external_perimeter_speed = config.print.items.opt("external_perimeter_speed").get<FloatOrPercentage>().float_value() * 60.;
        parser.parse_buffer(gcode, [&has_cw_loops, &has_outwards_move, &starts_on_convex_point, &external_loops, &current_loop, external_perimeter_speed, model]
            (GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (line.extruding(self) && line.dist_XY(self) > 0) {
                if (current_loop.empty())
                    current_loop.points.emplace_back(self.xy_scaled());
                current_loop.points.emplace_back(line.new_XY_scaled(self));
            } else if (! line.cmd_is("M73")) {
                // skips remaining time lines (M73)
                if (! current_loop.empty()) {
                    if (Slic3r::Biz::Algorithms::Polygon::is_clockwise(current_loop))
                        has_cw_loops = true;
                    if (is_approx<double>(self.f(), external_perimeter_speed)) {
                        // reset counter for second object
                        coord_t z = scaled<coord_t>(self.z());
                        auto it = external_loops.find(z);
                        if (it == external_loops.end())
                            it = external_loops.insert(std::make_pair(z, 0)).first;
                        else if (it->second == 2)
                            it->second = 0;
                        ++ it->second;
                        bool is_contour          = it->second == 2;
                        bool is_hole             = it->second == 1;
                        // Testing whether the move point after loop ends up inside the extruded loop.
                        bool loop_contains_point = Slic3r::Biz::Algorithms::Polygon::contains(current_loop, line.new_XY_scaled(self));
                        if (// contour should include destination
                            (! loop_contains_point && is_contour) ||
                            // hole should not
                            (loop_contains_point && is_hole))
                            has_outwards_move = true;
                        if (model == Test::TestMesh::cube_with_concave_hole) {
                            // check that loop starts at a concave vertex
                            double cross = cross2((current_loop.points.front() - current_loop.points[current_loop.points.size() - 2]).cast<double>(), (current_loop.points[1] - current_loop.points.front()).cast<double>());
                            bool   convex = cross > 0.;
                            if ((convex && is_contour) || (! convex && is_hole))
                                starts_on_convex_point = true;
                        }
                    }
                    current_loop.clear();
                }
            }
        });
        THEN("all perimeters extruded ccw") {
            REQUIRE(! has_cw_loops);
        }

        // FIXME Lukas H.: Arachne is printing external loops before hole loops in this test case.
        if (config.print.items.opt("perimeter_generator").get<Domain::PerimeterGeneratorType>() == Domain::PerimeterGeneratorType::Arachne) {
            THEN("move outwards after completing external loop") {
//                REQUIRE(! has_outwards_move);
            }
            // FIXME Lukas H.: Disable this test for Arachne because it is failing and needs more investigation.
            THEN("loops start on concave point if any") {
//                REQUIRE(! starts_on_convex_point);
            }
        } else {
            THEN("move inwards after completing external loop") {
                REQUIRE(! has_outwards_move);
            }
            THEN("loops start on concave point if any") {
                REQUIRE(! starts_on_convex_point);
            }
        }

    };
    // Reusing the config above.
    config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{68.0});
    GIVEN("Cube with hole") { test(Test::TestMesh::cube_with_hole); }
    GIVEN("Cube with concave hole") { test(Test::TestMesh::cube_with_concave_hole); }

    WHEN("Bridging perimeters enabled") {
        // Reusing the config above.
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("perimeter_speed").set(77.0);
        config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{66});
        config.print.items.opt("enable_dynamic_overhang_speeds").set(false);
        config.print.items.opt("bridge_speed").set(99.0);
        config.filament.at(0).items.opt("cooling").set(true);
        config.filament.at(0).items.opt("fan_below_layer_time").set(0.0);
        config.filament.at(0).items.opt("slowdown_below_layer_time").set(0.0);
        config.filament.at(0).items.opt("bridge_fan_speed").set(100);
        // The highest allowed value, far from the flow of the other perimeters.
        config.print.items.opt("bridge_flow_ratio").set(2.0);
        config.print.items.opt("overhangs").set(true);

        std::string gcode = Slic3r::Test::slice({ mesh(Slic3r::Test::TestMesh::overhang) }, config);

        THEN("Bridging is applied to bridging perimeters") {
            GCodeReader  parser;
            // print Z => speeds
            std::map<coord_t, std::set<double>> layer_speeds;
            int          fan_speed = 0;
            const double perimeter_speed            = config.print.items.opt("perimeter_speed").get<double>() * 60.;
            const double external_perimeter_speed   = config.print.items.opt("external_perimeter_speed").get<FloatOrPercentage>().float_value() * 60.;
            const double bridge_speed               = config.print.items.opt("bridge_speed").get<double>() * 60.;
            const double nozzle_dmr                 = std::get<double>(config.hw_config.tools.front().features.at("nozzle_diameter"));
            const double filament_dmr               = config.filament.at(0).items.opt("filament_diameter").get<double>();
            const double bridge_mm_per_mm           = sqr(nozzle_dmr / filament_dmr) * config.print.items.opt("bridge_flow_ratio").get<double>();
            parser.parse_buffer(gcode, [&layer_speeds, &fan_speed, perimeter_speed, external_perimeter_speed, bridge_speed, bridge_mm_per_mm]
                (GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                if (line.cmd_is("M107"))
                    fan_speed = 0;
                else if (line.cmd_is("M106"))
                    line.has_value('S', fan_speed);
                else if (line.extruding(self) && line.dist_XY(self) > 0) {
                    double feedrate = line.new_F(self);
                    REQUIRE((is_approx(feedrate, perimeter_speed) || is_approx(feedrate, external_perimeter_speed) || is_approx(feedrate, bridge_speed)));
                    layer_speeds[self.z()].insert(feedrate);
                    bool   bridging  = is_approx(feedrate, bridge_speed);
                    double mm_per_mm = line.dist_E(self) / line.dist_XY(self);
                    // Fan enabled at full speed when bridging, disabled when not bridging.
                    REQUIRE((! bridging || fan_speed == 255));
                    REQUIRE((bridging || fan_speed == 0));
                    // When bridging, bridge flow is applied.
                    REQUIRE((! bridging || std::abs(mm_per_mm - bridge_mm_per_mm) <= 0.01));
                }
            });
            // only overhang layer has more than one speed
            size_t num_overhangs = std::count_if(layer_speeds.begin(), layer_speeds.end(), [](const std::pair<double, std::set<double>> &v){ return v.second.size() > 1; });
            REQUIRE(num_overhangs == 1);
        }
    }

    GIVEN("iPad stand") {
        WHEN("Extra perimeters enabled") {
            TestConfig config;
            config.print.items.opt("skirts").set(0);
            config.print.items.opt("perimeters").set(3);
            config.print.items.opt("layer_height").set(0.4);
            config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.35});
            config.print.items.opt("extra_perimeters").set(true);
            // to prevent speeds from being altered
            config.filament.at(0).items.opt("cooling").set(false);
            // to prevent speeds from being altered
            config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
            config.print.items.opt("perimeter_speed").set(99.0);
            config.print.items.opt("external_perimeter_speed").set(FloatOrPercentage{99.0});
            config.print.items.opt("small_perimeter_speed").set(FloatOrPercentage{99.0});

            config.print.items.opt("thin_walls").set(false);

            std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::ipadstand }, config);
            // z => number of loops
            std::map<coord_t, int> perimeters;
            bool                   in_loop         = false;
            const double           perimeter_speed = config.print.items.opt("perimeter_speed").get<double>() * 60.;
            GCodeReader            parser;
            parser.parse_buffer(gcode, [&perimeters, &in_loop, perimeter_speed](GCodeReader &self, const GCodeReader::GCodeLine &line)
            {
                if (line.extruding(self) && line.dist_XY(self) > 0 && is_approx<double>(line.new_F(self), perimeter_speed)) {
                    if (! in_loop) {
                        coord_t z = scaled<coord_t>(self.z());
                        auto it = perimeters.find(z);
                        if (it == perimeters.end())
                            it = perimeters.insert(std::make_pair(z, 0)).first;
                        ++ it->second;
                    }
                    in_loop = true;
                } else if (! line.cmd_is("M73")) {
                    // skips remaining time lines (M73)
                    in_loop = false;
                }
            });
            THEN("no superfluous extra perimeters") {
                const auto num_perimeters = config.print.items.opt("perimeters").get<int>();
                size_t extra_perimeters = std::count_if(perimeters.begin(), perimeters.end(), [num_perimeters](const std::pair<const coord_t, int> &v){ return (v.second % num_perimeters) > 0; });
                REQUIRE(extra_perimeters == 0);
            }
        }
    }
}

SCENARIO("Some weird coverage test", "[Perimeters]")
{
    TestConfig config{1, 0.4};
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("perimeter_extrusion_width").set(FloatOrPercentage{0.4});
    config.print.items.opt("external_perimeter_extrusion_width").set(FloatOrPercentage{0.4});
    config.print.items.opt("infill_extrusion_width").set(FloatOrPercentage{0.53});
    config.print.items.opt("solid_infill_extrusion_width").set(FloatOrPercentage{0.53});

    // we just need a pre-filled Print object
    Print print;
    Domain::Model model;
    Slic3r::Test::init_print({ Test::TestMesh::cube_20x20x20 }, print, model, config);

    // override a layer's slices
    ExPolygon expolygon;
    expolygon.contour = {
        {-71974463,-139999376},{-71731792,-139987456},{-71706544,-139985616},{-71682119,-139982639},{-71441248,-139946912},{-71417487,-139942895},{-71379384,-139933984},{-71141800,-139874480},
        {-71105247,-139862895},{-70873544,-139779984},{-70838592,-139765856},{-70614943,-139660064},{-70581783,-139643567},{-70368368,-139515680},{-70323751,-139487872},{-70122160,-139338352},
        {-70082399,-139306639},{-69894800,-139136624},{-69878679,-139121327},{-69707992,-138933008},{-69668575,-138887343},{-69518775,-138685359},{-69484336,-138631632},{-69356423,-138418207},
        {-69250040,-138193296},{-69220920,-138128976},{-69137992,-137897168},{-69126095,-137860255},{-69066568,-137622608},{-69057104,-137582511},{-69053079,-137558751},{-69017352,-137317872},
        {-69014392,-137293456},{-69012543,-137268207},{-68999369,-137000000},{-63999999,-137000000},{-63705947,-136985551},{-63654984,-136977984},{-63414731,-136942351},{-63364756,-136929840},
        {-63129151,-136870815},{-62851950,-136771631},{-62585807,-136645743},{-62377483,-136520895},{-62333291,-136494415},{-62291908,-136463728},{-62096819,-136319023},{-62058644,-136284432},
        {-61878676,-136121328},{-61680968,-135903184},{-61650275,-135861807},{-61505591,-135666719},{-61354239,-135414191},{-61332211,-135367615},{-61228359,-135148063},{-61129179,-134870847},
        {-61057639,-134585262},{-61014451,-134294047},{-61000000,-134000000},{-61000000,-107999999},{-61014451,-107705944},{-61057639,-107414736},{-61129179,-107129152},{-61228359,-106851953},
        {-61354239,-106585808},{-61505591,-106333288},{-61680967,-106096816},{-61878675,-105878680},{-62096820,-105680967},{-62138204,-105650279},{-62333292,-105505591},{-62585808,-105354239},
        {-62632384,-105332207},{-62851951,-105228360},{-62900463,-105211008},{-63129152,-105129183},{-63414731,-105057640},{-63705947,-105014448},{-63999999,-105000000},{-68999369,-105000000},
        {-69012543,-104731792},{-69014392,-104706544},{-69017352,-104682119},{-69053079,-104441248},{-69057104,-104417487},{-69066008,-104379383},{-69125528,-104141799},{-69137111,-104105248},
        {-69220007,-103873544},{-69234136,-103838591},{-69339920,-103614943},{-69356415,-103581784},{-69484328,-103368367},{-69512143,-103323752},{-69661647,-103122160},{-69693352,-103082399},
        {-69863383,-102894800},{-69878680,-102878679},{-70066999,-102707992},{-70112656,-102668576},{-70314648,-102518775},{-70368367,-102484336},{-70581783,-102356424},{-70806711,-102250040},
        {-70871040,-102220919},{-71102823,-102137992},{-71139752,-102126095},{-71377383,-102066568},{-71417487,-102057104},{-71441248,-102053079},{-71682119,-102017352},{-71706535,-102014392},
        {-71731784,-102012543},{-71974456,-102000624},{-71999999,-102000000},{-104000000,-102000000},{-104025536,-102000624},{-104268207,-102012543},{-104293455,-102014392},
        {-104317880,-102017352},{-104558751,-102053079},{-104582512,-102057104},{-104620616,-102066008},{-104858200,-102125528},{-104894751,-102137111},{-105126455,-102220007},
        {-105161408,-102234136},{-105385056,-102339920},{-105418215,-102356415},{-105631632,-102484328},{-105676247,-102512143},{-105877839,-102661647},{-105917600,-102693352},
        {-106105199,-102863383},{-106121320,-102878680},{-106292007,-103066999},{-106331424,-103112656},{-106481224,-103314648},{-106515663,-103368367},{-106643575,-103581783},
        {-106749959,-103806711},{-106779080,-103871040},{-106862007,-104102823},{-106873904,-104139752},{-106933431,-104377383},{-106942896,-104417487},{-106946920,-104441248},
        {-106982648,-104682119},{-106985607,-104706535},{-106987456,-104731784},{-107000630,-105000000},{-112000000,-105000000},{-112294056,-105014448},{-112585264,-105057640},
        {-112870848,-105129184},{-112919359,-105146535},{-113148048,-105228360},{-113194624,-105250392},{-113414191,-105354239},{-113666711,-105505591},{-113708095,-105536279},
        {-113903183,-105680967},{-114121320,-105878679},{-114319032,-106096816},{-114349720,-106138200},{-114494408,-106333288},{-114645760,-106585808},{-114667792,-106632384},
        {-114771640,-106851952},{-114788991,-106900463},{-114870815,-107129151},{-114942359,-107414735},{-114985551,-107705943},{-115000000,-107999999},{-115000000,-134000000},
        {-114985551,-134294048},{-114942359,-134585263},{-114870816,-134870847},{-114853464,-134919359},{-114771639,-135148064},{-114645759,-135414192},{-114494407,-135666720},
        {-114319031,-135903184},{-114121320,-136121327},{-114083144,-136155919},{-113903184,-136319023},{-113861799,-136349712},{-113666711,-136494416},{-113458383,-136619264},
        {-113414192,-136645743},{-113148049,-136771631},{-112870848,-136870815},{-112820872,-136883327},{-112585264,-136942351},{-112534303,-136949920},{-112294056,-136985551},
        {-112000000,-137000000},{-107000630,-137000000},{-106987456,-137268207},{-106985608,-137293440},{-106982647,-137317872},{-106946920,-137558751},{-106942896,-137582511},
        {-106933991,-137620624},{-106874471,-137858208},{-106862888,-137894751},{-106779992,-138126463},{-106765863,-138161424},{-106660080,-138385055},{-106643584,-138418223},
        {-106515671,-138631648},{-106487855,-138676256},{-106338352,-138877839},{-106306647,-138917600},{-106136616,-139105199},{-106121320,-139121328},{-105933000,-139291999},
        {-105887344,-139331407},{-105685351,-139481232},{-105631632,-139515663},{-105418216,-139643567},{-105193288,-139749951},{-105128959,-139779072},{-104897175,-139862016},
        {-104860247,-139873904},{-104622616,-139933423},{-104582511,-139942896},{-104558751,-139946912},{-104317880,-139982656},{-104293463,-139985616},{-104268216,-139987456},
        {-104025544,-139999376},{-104000000,-140000000},{-71999999,-140000000}
    };
    expolygon.holes = {
        {{-105000000,-138000000},{-105000000,-104000000},{-71000000,-104000000},{-71000000,-138000000}},
        {{-69000000,-132000000},{-69000000,-110000000},{-64991180,-110000000},{-64991180,-132000000}},
        {{-111008824,-132000000},{-111008824,-110000000},{-107000000,-110000000},{-107000000,-132000000}}
    };
    PrintObject *object = print.get_object(0);
    object->slice();
    Layer       *layer = object->get_layer(1);
    LayerRegion *layerm = layer->get_region(0);
    layerm->m_slices.clear();
    layerm->m_slices.append({ expolygon }, stInternal);
    layer->lslices = { expolygon };
    layer->lslices_ex = { { get_extents(expolygon) } };
    
    // make perimeters
    layer->make_perimeters();
    
    // compute the covered area
    Flow pflow = layerm->flow(frPerimeter);
    Flow iflow = layerm->flow(frInfill);
    Polygons covered_by_perimeters;
    Polygons covered_by_infill;
    {
        Polygons acc;
        for (const ExtrusionEntity *ee : layerm->perimeters())
            for (const ExtrusionEntity *ee : dynamic_cast<const ExtrusionEntityCollection*>(ee)->entities)
                append(acc, offset(Slic3r::Biz::Algorithms::Polygon::split_at_first_point(dynamic_cast<const ExtrusionLoop*>(ee)->polygon()), float(pflow.scaled_width() / 2.f + SCALED_EPSILON)));
        covered_by_perimeters = union_(acc);
    }
    {
        Polygons acc;
        for (const ExPolygon &expolygon : layerm->fill_expolygons())
            append(acc, Slic3r::Biz::Algorithms::ExPolygon::to_polygons(expolygon));
        for (const ExtrusionEntity *ee : layerm->thin_fills().entities)
            append(acc, offset(dynamic_cast<const ExtrusionPath*>(ee)->polyline, float(iflow.scaled_width() / 2.f + SCALED_EPSILON)));
        covered_by_infill = union_(acc);
    }
    
    // compute the non covered area
    ExPolygons non_covered = diff_ex(to_polygons(layerm->slices().surfaces), union_(covered_by_perimeters, covered_by_infill));
    
    /*
    if (0) {
        printf "max non covered = %f\n", List::Util::max(map unscale unscale $_->area, @$non_covered);
        require "Slic3r/SVG.pm";
        Slic3r::SVG::output(
            "gaps.svg",
            expolygons          => [ map $_->expolygon, @{$layerm->slices} ],
            red_expolygons      => union_ex([ map @$_, (@$covered_by_perimeters, @$covered_by_infill) ]),
            green_expolygons    => union_ex($non_covered),
            no_arrows           => 1,
            polylines           => [
                map $_->polygon->split_at_first_point, map @$_, @{$layerm->perimeters},
            ],
        );
    }
    */
    THEN("no gap between perimeters and infill") {
        size_t num_non_convered = std::count_if(non_covered.begin(), non_covered.end(), 
            [&iflow](const ExPolygon &ex){ return ex.area() > sqr(double(iflow.scaled_width())); });
        REQUIRE(num_non_convered == 0);
    }
}

SCENARIO("Perimeters3", "[Perimeters]")
{
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("perimeters").set(3);
    config.print.items.opt("layer_height").set(0.15);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.35});
    config.print.items.opt("bridge_speed").set(99.0);
    config.print.items.opt("enable_dynamic_overhang_speeds").set(false);
            // to prevent bridging over sparse infill
    config.print.items.opt("fill_density").set(Percentage{0.0});
    config.print.items.opt("overhangs").set(true);
            // to prevent speeds from being altered
    config.filament.at(0).items.opt("cooling").set(false);
            // to prevent speeds from being altered
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});

    auto test = [&config](const Vec3d& scale, double rotation = 0.)
    {
        Domain::TriangleMesh v = mesh(Slic3r::Test::TestMesh::V, Vec3d::Zero(), scale);
        if (rotation != 0.)
            v.rotate(float(rotation), Domain::Axis::Z);
        std::string gcode = Slic3r::Test::slice({v}, config);
        GCodeReader         parser;
        std::set<coord_t>   z_with_bridges;
        const double        bridge_speed = config.print.items.opt("bridge_speed").get<double>() * 60.;
        parser.parse_buffer(gcode, [&z_with_bridges, bridge_speed](GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (line.extruding(self) && line.dist_XY(self) > 0 && is_approx<double>(line.new_F(self), bridge_speed))
                z_with_bridges.insert(scaled<coord_t>(self.z()));
        });
        return z_with_bridges.size();
    };

    GIVEN("V shape, unscaled") {
        int n = test(Vec3d(1., 1., 1.));
        // One bridge layer under the V middle and one layer (two briding areas) under tops
        THEN("no overhangs printed with bridge speed") {
            REQUIRE(n == 2);
        }
    }
    GIVEN("V shape, unscaled, rotated by 90 degrees")
    {
        // The first solid layer under the V middle is a narrow strip over the void, bridged along
        // its length. The bridge is to be widened to carry the wider layers above it, as unrotated.
        int n = test(Vec3d(1., 1., 1.), 0.5 * M_PI);
        THEN("bridge speed on two layers, as unrotated")
        {
            REQUIRE(n == 2);
        }
    }
    GIVEN("V shape, scaled 3x in X") {
        int n = test(Vec3d(3., 1., 1.));
        // except for the two internal solid layers above void
        THEN("overhangs printed with bridge speed") {
            REQUIRE(n > 2);
        }
    }
}

SCENARIO("Perimeters4", "[Perimeters]")
{
    TestConfig config;
    config.print.items.opt("seam_position").set(Domain::SeamPosition::spRandom);
    std::string gcode = Slic3r::Test::slice({ Slic3r::Test::TestMesh::cube_20x20x20 }, config);
    THEN("successful generation of G-code with seam_position = random") {
        REQUIRE(! gcode.empty());
    }
}

SCENARIO("Seam alignment", "[Perimeters]")
{
    auto test = [&](Test::TestMesh model) {
        TestConfig config;
        config.print.items.opt("seam_position").set(Domain::SeamPosition::spAligned);
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("perimeters").set(1);
        config.print.items.opt("fill_density").set(Percentage{0.0});
        config.print.items.opt("top_solid_layers").set(0);
        config.print.items.opt("bottom_solid_layers").set(0);
        config.print.items.opt("retract_layer_change").set(false);

        std::string gcode = Slic3r::Test::slice({ model }, config);
        bool        was_extruding = false;
        Points      seam_points;
        GCodeReader parser;
        parser.parse_buffer(gcode, [&was_extruding, &seam_points](GCodeReader &self, const GCodeReader::GCodeLine &line)
        {
            if (line.extruding(self)) {
                if (! was_extruding)
                    seam_points.emplace_back(self.xy_scaled());
                was_extruding = true;
            } else if (! line.cmd_is("M73")) {
                // skips remaining time lines (M73)
                was_extruding = false;
            }
        });
        THEN("seam is aligned") {
            size_t num_not_aligned = 0;
            for (size_t i = 1; i < seam_points.size(); ++ i) {
                double d = (seam_points[i] - seam_points[i - 1]).cast<double>().norm();
                // Seams shall be aligned up to 3mm.
                if (d > scaled<double>(3.))
                    ++ num_not_aligned;
            }
            REQUIRE(num_not_aligned == 0);
        }
    };

    GIVEN("20mm cube") {
        test(Slic3r::Test::TestMesh::cube_20x20x20);
    }
    GIVEN("small_dorito") {
        test(Slic3r::Test::TestMesh::small_dorito);
    }
}

namespace {

// Bounding box of the points of the polylines: min x, min y, max x, max y.
std::array<coord_t, 4> extents(const Polylines& polylines)
{
    std::array<coord_t, 4> box{
        std::numeric_limits<coord_t>::max(),
        std::numeric_limits<coord_t>::max(),
        std::numeric_limits<coord_t>::lowest(),
        std::numeric_limits<coord_t>::lowest()
    };
    for (const Polyline& polyline : polylines)
        for (const Point& p : polyline.points) {
            box[0] = std::min(box[0], p.x());
            box[1] = std::min(box[1], p.y());
            box[2] = std::max(box[2], p.x());
            box[3] = std::max(box[3], p.y());
        }
    return box;
}

// The largest distance in mm of a point of the polylines from the boundary of their convex hull. A smooth
// convex loop lies on its hull, while fuzzy skin moves its points inside the hull by up to its thickness
// (0.3 mm).
double distance_inside_convex_hull(const Polylines& polylines)
{
    Points points;
    for (const Polyline& polyline : polylines)
        append(points, polyline.points);
    const Lines hull    = Biz::Algorithms::Polygon::to_lines(Geometry::convex_hull(points));
    double max_distance = 0.;
    for (const Point& p : points) {
        double distance = std::numeric_limits<double>::max();
        for (const Line& line : hull)
            distance = std::min(distance, Biz::Algorithms::Line::distance_to(line, p));
        max_distance = std::max(max_distance, distance);
    }
    return unscaled(max_distance);
}

} // namespace

namespace {

// A 20 x 20 x 5 mm box whose outer walls are painted with fuzzy skin.
Domain::ModelObject* add_box_with_painted_walls(Domain::Model& model)
{
    indexed_triangle_set box_its     = Biz::Algorithms::TriangleMesh::its_make_cube(20., 20., 5.);
    const std::vector<Vec3f> normals = Biz::Algorithms::TriangleMesh::its_face_normals(box_its);
    std::vector<int> outer_wall_facets;
    for (size_t facet = 0; facet < normals.size(); ++facet)
        if (std::abs(normals[facet].z()) < 0.5f)
            outer_wall_facets.push_back(int(facet));
    REQUIRE(outer_wall_facets.size() == 8);

    Domain::ModelObject* object = model.add_object();
    object->name += "box.stl";
    Domain::ModelVolume* volume =
        Biz::Algorithms::ModelObject::add_volume(object, Domain::TriangleMesh(std::move(box_its)));
    Biz::Algorithms::TriangleSelector selector{volume->mesh()};
    for (const int facet : outer_wall_facets)
        selector.set_facet(facet, Domain::TriangleSelector::TriangleStateType::FUZZY_SKIN);
    volume->fuzzy_skin_facets.triangle_splitting_data = selector.serialize();
    REQUIRE(volume->is_fuzzy_skin_painted());
    return object;
}

} // namespace

TEST_CASE("Painted fuzzy skin stays on the painted walls", "[Perimeters][FuzzySkin]")
{
    // Only the outer walls of a 20 mm box are painted with fuzzy skin. A modifier in the middle of the box
    // gives a 4 x 4 mm column another number of perimeters, so the column has its own perimeters and the
    // perimeters of the box run around it, 8 mm away from the painted walls. The painted walls cover most
    // of each layer, but the inside of the layer is not painted, so none of the perimeters around or in
    // the column is fuzzy.
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    Domain::Model model;
    Domain::ModelObject* object = add_box_with_painted_walls(model);
    Domain::TriangleMesh column = Biz::Algorithms::TriangleMesh::make_cube(4., 4., 5.);
    column.translate(Vec3f(8.f, 8.f, 0.f));
    Domain::ModelVolume* modifier = Biz::Algorithms::ModelObject::
        add_volume(object, std::move(column), Domain::ModelVolumeType::PARAMETER_MODIFIER);
    modifier->volume_settings.overrides.set("perimeters", 1);
    object->add_instance();
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();

    const PrintObject& print_object = *print.objects().front();
    const Layer& layer              = *print_object.get_layer(int(print_object.layer_count() / 2));
    // Each perimeter loop around or in the 4 mm column is less than 10 mm wide, the outer ones about 20 mm.
    std::vector<Polylines> column_loops;
    Polylines outer;
    for (const LayerRegion* layerm : layer.regions())
        for (const ExtrusionEntity* entity : layerm->perimeters().flatten().entities) {
            if (!entity->role().is_perimeter())
                continue;
            Polylines polylines              = entity->as_polylines();
            const std::array<coord_t, 4> box = extents(polylines);
            if (box[2] - box[0] < scaled<coord_t>(10.))
                column_loops.emplace_back(std::move(polylines));
            else if (entity->role().is_external_perimeter())
                append(outer, std::move(polylines));
        }
    REQUIRE(column_loops.size() >= 2);
    REQUIRE(!outer.empty());
    for (size_t i = 0; i < column_loops.size(); ++i) {
        INFO("perimeter loop " << i << " around the column");
        CHECK(distance_inside_convex_hull(column_loops[i]) < 0.02);
    }
    CHECK(distance_inside_convex_hull(outer) > 0.1);
}

TEST_CASE(
    "Painted fuzzy skin stays with a negative XY size compensation",
    "[Perimeters][FuzzySkin]"
)
{
    // A negative XY size compensation moves the external perimeter inwards after the painting has been
    // projected to the layers. The external perimeter of the painted walls must still be fuzzy.
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("xy_size_compensation").set(-0.3);
    Domain::Model model;
    add_box_with_painted_walls(model)->add_instance();
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();

    const PrintObject& print_object = *print.objects().front();
    const Layer& layer              = *print_object.get_layer(int(print_object.layer_count() / 2));
    Polylines outer;
    for (const LayerRegion* layerm : layer.regions())
        for (const ExtrusionEntity* entity : layerm->perimeters().flatten().entities)
            if (entity->role().is_external_perimeter())
                append(outer, entity->as_polylines());
    REQUIRE(!outer.empty());
    CHECK(distance_inside_convex_hull(outer) > 0.1);
}

namespace {

// A size x depth x 5 mm box whose right half is covered by a modifier. The modifier reaches beyond the box on
// three sides, so it cuts the box in two halves along x = size / 2.
Domain::ModelVolume*
add_box_with_half_modifier(Domain::Model& model, const float size, const float depth)
{
    Domain::ModelObject* object = model.add_object();
    object->name += "box.stl";
    Biz::Algorithms::ModelObject::
        add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(size, depth, 5.));
    Domain::TriangleMesh half =
        Biz::Algorithms::TriangleMesh::make_cube(0.75 * size, 1.5 * size, 5.);
    half.translate(Vec3f(0.5f * size, -0.25f * size, 0.f));
    Domain::ModelVolume* modifier = Biz::Algorithms::ModelObject::
        add_volume(object, std::move(half), Domain::ModelVolumeType::PARAMETER_MODIFIER);
    object->add_instance();
    return modifier;
}

Domain::ModelVolume* add_box_with_half_modifier(Domain::Model& model, const float size = 20.f)
{
    return add_box_with_half_modifier(model, size, size);
}

// Adds a modifier over the right half of the object, x >= 10 mm, for objects up to 20 x 20 x 10 mm.
Domain::ModelVolume* add_half_modifier(Domain::ModelObject& object)
{
    Domain::TriangleMesh half = Biz::Algorithms::TriangleMesh::make_cube(15., 30., 15.);
    half.translate(Vec3f(10.f, -5.f, 0.f));
    return Biz::Algorithms::ModelObject::
        add_volume(&object, std::move(half), Domain::ModelVolumeType::PARAMETER_MODIFIER);
}

// Adds a box of the size at the position to the object.
void add_box(Domain::ModelObject& object, const Vec3f& size, const Vec3f& position)
{
    Domain::TriangleMesh box =
        Biz::Algorithms::TriangleMesh::make_cube(size.x(), size.y(), size.z());
    box.translate(position);
    Biz::Algorithms::ModelObject::add_volume(&object, std::move(box));
}

// Speeds that differ from each other and from the defaults, so that the role and the region of each
// G-code extrusion can be told from its feed rate.
constexpr double box_perimeter_speed               = 41.;
constexpr double box_external_perimeter_speed      = 31.;
constexpr double box_infill_speed                  = 53.;
constexpr double modifier_perimeter_speed          = 17.;
constexpr double modifier_external_perimeter_speed = 13.;
constexpr double modifier_infill_speed             = 23.;
constexpr double modifier_small_perimeter_speed    = 11.;
constexpr double box_top_solid_infill_speed        = 37.;
constexpr double modifier_top_solid_infill_speed   = 14.;

TestConfig speed_modifier_test_config()
{
    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("perimeters").set(2);
    config.print.items.opt("perimeter_speed").set(box_perimeter_speed);
    config.print.items.opt("external_perimeter_speed")
        .set(FloatOrPercentage{box_external_perimeter_speed});
    config.print.items.opt("small_perimeter_speed").set(FloatOrPercentage{Percentage{100}});
    config.print.items.opt("infill_speed").set(box_infill_speed);
    config.print.items.opt("top_solid_infill_speed")
        .set(FloatOrPercentage{box_top_solid_infill_speed});
    config.print.items.opt("fill_density").set(Percentage{20});
    config.print.items.opt("enable_dynamic_overhang_speeds").set(false);
    config.print.items.opt("first_layer_speed").set(FloatOrPercentage{Percentage{100}});
    // G2/G3 moves are not reported as extrusions by the reader.
    config.print.items.opt("arc_fitting").set(Domain::ArcFittingType::Disabled);
    // Keep the speeds from being altered.
    config.filament.at(0).items.opt("cooling").set(false);
    return config;
}

struct GCodeExtrusion
{
    Vec2d from;
    Vec2d to;
    double speed; // mm/s

    Vec2d middle() const
    {
        return 0.5 * (from + to);
    }
};

// Extrusions of the G-code between the heights z_min and z_max.
std::vector<GCodeExtrusion> extrusions_between(const std::string& gcode, double z_min, double z_max)
{
    std::vector<GCodeExtrusion> out;
    GCodeReader parser;
    parser.parse_buffer(
        gcode,
        [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
        {
            if (line.extruding(self)
                && line.dist_XY(self) > 0
                && self.z() > z_min
                && self.z() < z_max)
                out.push_back(
                    {Vec2d(self.x(), self.y()),
                     Vec2d(line.new_X(self), line.new_Y(self)),
                     line.new_F(self) / 60.}
                );
        }
    );
    return out;
}

bool has_speed(const GCodeExtrusion& extrusion, double speed)
{
    return std::abs(extrusion.speed - speed) < 0.01;
}

struct Box
{
    Vec2d min{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    Vec2d max{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};

    void merge(const GCodeExtrusion& extrusion)
    {
        min = min.cwiseMin(extrusion.from).cwiseMin(extrusion.to);
        max = max.cwiseMax(extrusion.from).cwiseMax(extrusion.to);
    }

    double center_x() const
    {
        return 0.5 * (min.x() + max.x());
    }

    double distance_from_outline(const Vec2d& p) const
    {
        return std::min({p.x() - min.x(), max.x() - p.x(), p.y() - min.y(), max.y() - p.y()});
    }
};

// Checks that the extrusions left of the border are printed with the box speed, right of it with the modifier
// speed. Extrusions with their middle closer to the border than the margin are not checked.
void check_speeds_by_half(
    const std::vector<GCodeExtrusion>& extrusions,
    const double border,
    const double box_speed,
    const double modifier_speed,
    const double margin = 1.5
)
{
    int left = 0, right = 0, wrong = 0;
    for (const GCodeExtrusion& extrusion : extrusions) {
        if (extrusion.middle().x() < border - margin) {
            ++left;
            wrong += !has_speed(extrusion, box_speed);
        } else if (extrusion.middle().x() > border + margin) {
            ++right;
            wrong += !has_speed(extrusion, modifier_speed);
        }
    }
    INFO("box speed " << box_speed << ", modifier speed " << modifier_speed);
    CHECK(left > 0);
    CHECK(right > 0);
    CHECK(wrong == 0);
}

// Extrusions with one of the speeds.
std::vector<GCodeExtrusion> with_speeds(
    const std::vector<GCodeExtrusion>& extrusions,
    const std::initializer_list<double> speeds
)
{
    std::vector<GCodeExtrusion> out;
    for (const GCodeExtrusion& extrusion : extrusions)
        if (std::ranges::any_of(speeds, [&](double speed) { return has_speed(extrusion, speed); }))
            out.push_back(extrusion);
    return out;
}

// Number of paths of the perimeters, thin fills and fills of the layer with ExtrusionAttributes::speed_region set.
size_t paths_with_speed_region(const Layer& layer)
{
    size_t count = 0;
    for (const LayerRegion* layerm : layer.regions())
        for (const ExtrusionEntityCollection* collection :
             {&layerm->perimeters(), &layerm->thin_fills(), &layerm->fills()})
            for_each_speed_region(*collection, [&count](uint16_t) { ++count; });
    return count;
}

// Print height of the first layer of the object sliced above the height z.
double first_layer_above(const PrintObject& print_object, const double z)
{
    for (const Layer* layer : print_object.layers())
        if (layer->slice_z > z)
            return layer->print_z;
    return 0.;
}

} // namespace

TEST_CASE(
    "Speed-type options are the speeds a modifier can override",
    "[Perimeters][SpeedModifier]"
)
{
    // A new speed option that a modifier can override has to be added to speed_type_options, or regions
    // differing in it would share their walls and fills and be printed with the speed of one of them.
    // The ironing speed is not used by the walls and fills, see the test of an ironing speed modifier.
    std::set<std::string> expected;
    for (const Domain::ConfigItemDef& def : Domain::get_defs_fdm().defs())
        if (def.category == Domain::ConfigItemDef::Category::Print_Speed
            && def.overrides_in.contains(Domain::FDMConfigLocation::Volume)
            && def.name != "ironing_speed")
            expected.insert(def.name);
    const std::set<std::string> actual(speed_type_options.begin(), speed_type_options.end());
    CHECK(actual == expected);
}

TEST_CASE("A speed modifier does not cut the perimeters", "[Perimeters][SpeedModifier]")
{
    // The modifier over the right half of the box changes only the perimeter speeds. The perimeters of the
    // box run around the whole box, as without the modifier, and their parts in the right half are printed
    // with the speeds of the modifier.
    const Domain::PerimeterGeneratorType generator =
        GENERATE(Domain::PerimeterGeneratorType::Classic, Domain::PerimeterGeneratorType::Arachne);
    INFO("perimeter generator " << int(generator));
    TestConfig config = speed_modifier_test_config();
    config.print.items.opt("perimeter_generator").set(generator);
    Domain::Model model;
    Domain::ModelVolume* modifier = add_box_with_half_modifier(model);
    modifier->volume_settings.overrides.set("perimeter_speed", modifier_perimeter_speed);
    modifier->volume_settings.overrides
        .set("external_perimeter_speed", FloatOrPercentage{modifier_external_perimeter_speed});
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::vector<GCodeExtrusion> extrusions = extrusions_between(Test::gcode(print), 2., 3.);

    std::vector<GCodeExtrusion> external_perimeters;
    std::vector<GCodeExtrusion> perimeters;
    for (const GCodeExtrusion& extrusion : extrusions) {
        if (has_speed(extrusion, box_external_perimeter_speed)
            || has_speed(extrusion, modifier_external_perimeter_speed))
            external_perimeters.push_back(extrusion);
        else if (has_speed(extrusion, box_perimeter_speed)
                 || has_speed(extrusion, modifier_perimeter_speed))
            perimeters.push_back(extrusion);
    }
    REQUIRE(!external_perimeters.empty());
    REQUIRE(!perimeters.empty());

    // The outline of the box, given by its external perimeter.
    Box box;
    for (const GCodeExtrusion& extrusion : external_perimeters)
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 19.);
    const double border = box.center_x(); // Left side of the modifier.

    int external_perimeters_inside = 0;
    for (const GCodeExtrusion& extrusion : external_perimeters)
        // A straight extrusion along the border ends on the outline, its middle is far from it.
        if (box.distance_from_outline(extrusion.middle()) > 1.)
            ++external_perimeters_inside;
    INFO(
        "external perimeter extrusions inside the box, along the modifier border: "
        << external_perimeters_inside
    );
    CHECK(external_perimeters_inside == 0);

    check_speeds_by_half(
        external_perimeters,
        border,
        box_external_perimeter_speed,
        modifier_external_perimeter_speed
    );
    check_speeds_by_half(perimeters, border, box_perimeter_speed, modifier_perimeter_speed);
}

TEST_CASE(
    "A modifier with speed-type options only does not split the perimeters",
    "[Perimeters][SpeedModifier]"
)
{
    // Each row sets one speed-type option in the modifier over the right half of the box. The perimeters of
    // the box are generated once for the whole box, so a middle layer has a single external perimeter loop.
    // The last rows are controls: another number of perimeters or no gap fill still make the modifier half
    // separate.
    struct Row
    {
        const char* option;
        std::function<void(Domain::ConfigOverrides&)> set;
        size_t external_loops;
    };

    const std::vector<Row> rows{
        {"perimeter_speed", [](Domain::ConfigOverrides& c) { c.set("perimeter_speed", 17.); }, 1},
        {"external_perimeter_speed",
         [](Domain::ConfigOverrides& c)
         { c.set("external_perimeter_speed", FloatOrPercentage{13.}); },
         1},
        {"small_perimeter_speed",
         [](Domain::ConfigOverrides& c) { c.set("small_perimeter_speed", FloatOrPercentage{11.}); },
         1},
        {"gap_fill_speed", [](Domain::ConfigOverrides& c) { c.set("gap_fill_speed", 9.); }, 1},
        {"bridge_speed", [](Domain::ConfigOverrides& c) { c.set("bridge_speed", 7.); }, 1},
        {"over_bridge_speed",
         [](Domain::ConfigOverrides& c) { c.set("over_bridge_speed", FloatOrPercentage{8.}); },
         1},
        {"infill_speed", [](Domain::ConfigOverrides& c) { c.set("infill_speed", 23.); }, 1},
        {"solid_infill_speed",
         [](Domain::ConfigOverrides& c) { c.set("solid_infill_speed", FloatOrPercentage{19.}); },
         1},
        {"top_solid_infill_speed",
         [](Domain::ConfigOverrides& c)
         { c.set("top_solid_infill_speed", FloatOrPercentage{14.}); },
         1},
        // Not a speed-type option, the ironing of each region is generated separately.
        {"ironing_speed", [](Domain::ConfigOverrides& c) { c.set("ironing_speed", 6.); }, 1},
        {"enable_dynamic_overhang_speeds",
         [](Domain::ConfigOverrides& c) { c.set("enable_dynamic_overhang_speeds", false); },
         1},
        {"overhang_speed_0",
         [](Domain::ConfigOverrides& c) { c.set("overhang_speed_0", FloatOrPercentage{3.}); },
         1},
        {"overhang_speed_1",
         [](Domain::ConfigOverrides& c) { c.set("overhang_speed_1", FloatOrPercentage{4.}); },
         1},
        {"overhang_speed_2",
         [](Domain::ConfigOverrides& c) { c.set("overhang_speed_2", FloatOrPercentage{5.}); },
         1},
        {"overhang_speed_3",
         [](Domain::ConfigOverrides& c) { c.set("overhang_speed_3", FloatOrPercentage{6.}); },
         1},
        {"perimeters (control)", [](Domain::ConfigOverrides& c) { c.set("perimeters", 3); }, 2},
        // Zero gap fill speed disables the gap fill.
        {"gap_fill_speed 0 (control)",
         [](Domain::ConfigOverrides& c) { c.set("gap_fill_speed", 0.); },
         2},
    };
    for (const Row& row : rows) {
        INFO("modifier sets " << row.option);
        TestConfig config = speed_modifier_test_config();
        // Dynamic overhang speeds are compared only when they are enabled.
        config.print.items.opt("enable_dynamic_overhang_speeds").set(true);
        Domain::Model model;
        row.set(add_box_with_half_modifier(model)->volume_settings.overrides);
        Print print;
        Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
        print.process();

        const PrintObject& print_object = *print.objects().front();
        const Layer& layer    = *print_object.get_layer(int(print_object.layer_count() / 2));
        size_t external_loops = 0;
        for (const LayerRegion* layerm : layer.regions())
            for (const ExtrusionEntity* entity : layerm->perimeters().flatten().entities)
                if (entity->is_loop() && entity->role().is_external_perimeter())
                    ++external_loops;
        CHECK(external_loops == row.external_loops);
    }
}

TEST_CASE("A speed modifier keeps its small perimeter speed", "[Perimeters][SpeedModifier]")
{
    // The loops of an 8 mm box are small perimeters. The modifier over the right half changes only the small
    // perimeter speed, which is not compared when the walls of regions are merged.
    TestConfig config = speed_modifier_test_config();
    config.print.items.opt("fill_density").set(Percentage{0});
    Domain::Model model;
    add_box_with_half_modifier(model, 8.f)
        ->volume_settings.overrides
        .set("small_perimeter_speed", FloatOrPercentage{modifier_small_perimeter_speed});
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::vector<GCodeExtrusion> extrusions = extrusions_between(Test::gcode(print), 2., 3.);

    // The small perimeter speed of the box is 100 % of its perimeter speed, the external perimeters of the box
    // are printed with their own lower speed.
    const std::vector<GCodeExtrusion> walls = with_speeds(
        extrusions,
        {box_perimeter_speed, box_external_perimeter_speed, modifier_small_perimeter_speed}
    );
    Box box;
    for (const GCodeExtrusion& extrusion : walls)
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 7.);
    const double border = box.center_x();

    // All walls, the external perimeter included, are printed with the small perimeter speed of their half.
    int left = 0, right = 0, wrong = 0;
    for (const GCodeExtrusion& extrusion : walls) {
        if (extrusion.middle().x() < border - 1.) {
            ++left;
            wrong += has_speed(extrusion, modifier_small_perimeter_speed);
        } else if (extrusion.middle().x() > border + 1.) {
            ++right;
            wrong += !has_speed(extrusion, modifier_small_perimeter_speed);
        }
    }
    CHECK(left > 0);
    CHECK(right > 0);
    CHECK(wrong == 0);
    check_speeds_by_half(
        with_speeds(extrusions, {box_perimeter_speed, modifier_small_perimeter_speed}),
        border,
        box_perimeter_speed,
        modifier_small_perimeter_speed,
        1.
    );
}

TEST_CASE(
    "A small perimeter of a speed modifier is not faster than the walls of the modifier",
    "[Perimeters][SpeedModifier]"
)
{
    // The small perimeter speed only slows down. On the modifier side, it is compared with the perimeter and
    // external perimeter speeds of the modifier, not with those of the box.
    TestConfig config = speed_modifier_test_config();
    config.print.items.opt("fill_density").set(Percentage{0});
    Domain::Model model;
    Domain::ConfigOverrides& overrides =
        add_box_with_half_modifier(model, 8.f)->volume_settings.overrides;
    overrides.set("small_perimeter_speed", FloatOrPercentage{47.});
    overrides.set("perimeter_speed", modifier_perimeter_speed);
    overrides.set("external_perimeter_speed", FloatOrPercentage{modifier_external_perimeter_speed});
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::vector<GCodeExtrusion> extrusions = extrusions_between(Test::gcode(print), 2., 3.);
    CHECK(with_speeds(extrusions, {47.}).empty());

    const std::vector<GCodeExtrusion> perimeters =
        with_speeds(extrusions, {box_perimeter_speed, modifier_perimeter_speed});
    const std::vector<GCodeExtrusion> external_perimeters =
        with_speeds(extrusions, {box_external_perimeter_speed, modifier_external_perimeter_speed});
    Box box;
    for (const GCodeExtrusion& extrusion : external_perimeters)
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 7.);
    check_speeds_by_half(
        perimeters,
        box.center_x(),
        box_perimeter_speed,
        modifier_perimeter_speed,
        1.
    );
    check_speeds_by_half(
        external_perimeters,
        box.center_x(),
        box_external_perimeter_speed,
        modifier_external_perimeter_speed,
        1.
    );
}

TEST_CASE(
    "A modifier without speed options does not split the extrusions",
    "[Perimeters][SpeedModifier]"
)
{
    // The walls of the box and of a modifier with another infill density or with the same speeds are generated
    // together, as before. Their extrusions are not split, so the G-code does not change.
    const bool same_speed = GENERATE(false, true);
    INFO(
        "modifier sets " << (same_speed ? "the perimeter speed of the box" : "the infill density")
    );
    TestConfig config = speed_modifier_test_config();
    Domain::Model model;
    Domain::ModelVolume* modifier = add_box_with_half_modifier(model);
    if (same_speed)
        modifier->volume_settings.overrides.set("perimeter_speed", box_perimeter_speed);
    else
        modifier->volume_settings.overrides.set("fill_density", Percentage{40});
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    print.process();

    const PrintObject& print_object = *print.objects().front();
    REQUIRE(print_object.layer_count() > 2);
    for (const Layer* layer : print_object.layers())
        CHECK(paths_with_speed_region(*layer) == 0);
}

TEST_CASE(
    "Changing a speed of a modifier updates the speeds of the walls",
    "[Perimeters][SpeedModifier]"
)
{
    // The modifier first has the speeds of the box, so the walls are not split. A new perimeter speed of the
    // modifier has to split them, although a speed change alone invalidates only the G-code export.
    TestConfig config = speed_modifier_test_config();
    Domain::Model model;
    Domain::ModelVolume* modifier = add_box_with_half_modifier(model);
    modifier->volume_settings.overrides.set("perimeter_speed", box_perimeter_speed);
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    Test::gcode(print);

    modifier->volume_settings.overrides.set("perimeter_speed", modifier_perimeter_speed);
    Test::update_print(print, model, config);
    const std::vector<GCodeExtrusion> extrusions = extrusions_between(Test::gcode(print), 2., 3.);
    const std::vector<GCodeExtrusion> perimeters =
        with_speeds(extrusions, {box_perimeter_speed, modifier_perimeter_speed});
    Box box;
    for (const GCodeExtrusion& extrusion : with_speeds(extrusions, {box_external_perimeter_speed}))
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 19.);
    check_speeds_by_half(perimeters, box.center_x(), box_perimeter_speed, modifier_perimeter_speed);
}

TEST_CASE(
    "A modifier setting only the ironing speed does not split the extrusions",
    "[Fill][SpeedModifier]"
)
{
    // The ironing of each region is generated with the speed of the region. The walls and fills of the box are
    // shared with the modifier and keep the speeds they have without the modifier.
    constexpr double box_ironing_speed      = 7.;
    constexpr double modifier_ironing_speed = 6.;
    TestConfig config                       = speed_modifier_test_config();
    config.print.items.opt("ironing").set(true);
    config.print.items.opt("ironing_type").set(Domain::IroningType::TopSurfaces);
    config.print.items.opt("ironing_speed").set(box_ironing_speed);

    Domain::Model model;
    add_box_with_half_modifier(model)
        ->volume_settings.overrides.set("ironing_speed", modifier_ironing_speed);
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::string gcode = Test::gcode(print);

    const PrintObject& print_object = *print.objects().front();
    REQUIRE(print_object.layer_count() > 2);
    for (const Layer* layer : print_object.layers())
        CHECK(paths_with_speed_region(*layer) == 0);

    Domain::Model model_without_modifier;
    Domain::ModelObject* object = model_without_modifier.add_object();
    object->name += "box.stl";
    add_box(*object, Vec3f(20.f, 20.f, 5.f), Vec3f::Zero());
    object->add_instance();
    Print print_without_modifier;
    Test::init_print(
        std::vector<Domain::TriangleMesh>{},
        print_without_modifier,
        model_without_modifier,
        config
    );
    const std::string gcode_without_modifier = Test::gcode(print_without_modifier);

    // The feed rates of all extrusions but the ironing are the same as without the modifier.
    const auto feed_rates = [](const std::string& gcode)
    {
        std::set<double> out;
        for (const GCodeExtrusion& extrusion : extrusions_between(gcode, 0., 100.))
            if (!has_speed(extrusion, box_ironing_speed)
                && !has_speed(extrusion, modifier_ironing_speed))
                out.insert(std::round(extrusion.speed * 100.) / 100.);
        return out;
    };
    CHECK(feed_rates(gcode) == feed_rates(gcode_without_modifier));

    const std::vector<GCodeExtrusion> top = extrusions_between(gcode, 4.5, 5.1);
    Box box;
    for (const GCodeExtrusion& extrusion : with_speeds(top, {box_external_perimeter_speed}))
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 19.);
    check_speeds_by_half(
        with_speeds(top, {box_ironing_speed, modifier_ironing_speed}),
        box.center_x(),
        box_ironing_speed,
        modifier_ironing_speed
    );
}

TEST_CASE("A speed modifier keeps its gap fill speed", "[Perimeters][SpeedModifier]")
{
    // A 1.2 mm thin wall gets one external perimeter loop with a gap fill inside. The modifier over the right
    // half changes only the gap fill speed. The wall is not cut at the border of the modifier, and the gap fill
    // in the right half is printed with the gap fill speed of the modifier.
    constexpr double box_gap_fill_speed      = 29.;
    constexpr double modifier_gap_fill_speed = 9.;
    TestConfig config                        = speed_modifier_test_config();
    config.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Classic);
    config.print.items.opt("gap_fill_enabled").set(true);
    config.print.items.opt("gap_fill_speed").set(box_gap_fill_speed);
    Domain::Model model;
    add_box_with_half_modifier(model, 24.f, 1.2f)
        ->volume_settings.overrides.set("gap_fill_speed", modifier_gap_fill_speed);
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::vector<GCodeExtrusion> extrusions = extrusions_between(Test::gcode(print), 2., 3.);

    const std::vector<GCodeExtrusion> external_perimeters =
        with_speeds(extrusions, {box_external_perimeter_speed});
    Box box;
    for (const GCodeExtrusion& extrusion : external_perimeters)
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 23.);
    const double border = box.center_x();

    // A wall cut at the border would have an external perimeter across the wall there.
    int external_perimeters_across = 0;
    for (const GCodeExtrusion& extrusion : external_perimeters)
        if (std::abs(extrusion.middle().x() - border) < 1.
            && std::abs(extrusion.to.x() - extrusion.from.x()) < 0.1)
            ++external_perimeters_across;
    CHECK(external_perimeters_across == 0);

    check_speeds_by_half(
        with_speeds(extrusions, {box_gap_fill_speed, modifier_gap_fill_speed}),
        border,
        box_gap_fill_speed,
        modifier_gap_fill_speed
    );
}

TEST_CASE("A speed modifier keeps its speed over bridges", "[Fill][SpeedModifier]")
{
    // A 20 x 20 x 3 mm slab lies on two 5 mm wide legs at its front and back, so both halves bridge the 10 mm
    // between them in the same direction, and the solid infill of the layer above the bridge is shared by the
    // halves. It is printed with the over bridge speed. The modifier over the right half changes only the over
    // bridge speed. A zero over bridge speed does not limit the solid infill speed.
    constexpr double solid_infill_speed = 43.;
    const auto [box_over_bridge_speed, modifier_over_bridge_speed] =
        GENERATE(std::pair{19., 7.}, std::pair{0., 7.}, std::pair{19., 0.});
    INFO(
        "over bridge speed of the box "
        << box_over_bridge_speed
        << ", of the modifier "
        << modifier_over_bridge_speed
    );
    TestConfig config = speed_modifier_test_config();
    config.print.items.opt("solid_infill_speed").set(FloatOrPercentage{solid_infill_speed});
    config.print.items.opt("over_bridge_speed").set(FloatOrPercentage{box_over_bridge_speed});
    config.print.items.opt("bottom_solid_layers").set(3);
    config.print.items.opt("top_solid_layers").set(3);
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "bridge.stl";
    add_box(*object, Vec3f(20.f, 5.f, 3.f), Vec3f::Zero());
    add_box(*object, Vec3f(20.f, 5.f, 3.f), Vec3f(0.f, 15.f, 0.f));
    add_box(*object, Vec3f(20.f, 20.f, 3.f), Vec3f(0.f, 0.f, 3.f));
    add_half_modifier(*object)->volume_settings.overrides.set(
        "over_bridge_speed",
        FloatOrPercentage{modifier_over_bridge_speed}
    );
    object->add_instance();
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::string gcode = Test::gcode(print);

    // The first layer of the slab is the bridge, the solid infill of the layer above lies over it.
    const PrintObject& print_object = *print.objects().front();
    const Layer* bridge_layer       = nullptr;
    for (const Layer* layer : print_object.layers())
        if (bridge_layer == nullptr && layer->slice_z > 3.)
            bridge_layer = layer;
    REQUIRE(bridge_layer != nullptr);
    REQUIRE(bridge_layer->upper_layer != nullptr);
    const double z = bridge_layer->upper_layer->print_z;

    const auto speed_over_bridge = [&](const double over_bridge_speed)
    {
        return over_bridge_speed > 0. ?
            std::min(solid_infill_speed, over_bridge_speed) :
            solid_infill_speed;
    };
    const std::vector<GCodeExtrusion> layer = extrusions_between(gcode, z - 0.01, z + 0.01);
    // The object is placed on the bed, its outline is given by the external perimeter.
    Box box;
    for (const GCodeExtrusion& extrusion : with_speeds(layer, {box_external_perimeter_speed}))
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 19.);
    std::vector<GCodeExtrusion> over_bridge;
    for (const GCodeExtrusion& extrusion : with_speeds(
             layer,
             {solid_infill_speed, box_over_bridge_speed, modifier_over_bridge_speed}
         ))
    {
        const Vec2d position = extrusion.middle() - box.min;
        if (position.x() > 2. && position.x() < 18. && position.y() > 6. && position.y() < 14.)
            over_bridge.push_back(extrusion);
    }
    check_speeds_by_half(
        over_bridge,
        box.center_x(),
        speed_over_bridge(box_over_bridge_speed),
        speed_over_bridge(modifier_over_bridge_speed)
    );
}

TEST_CASE("Dynamic overhang speeds of a speed modifier", "[Perimeters][SpeedModifier]")
{
    // A 20 x 20 mm box stands on a 20 x 10 mm one, so the back half of its first layers overhangs. Only the
    // modifier over the right half enables the dynamic overhang speeds. The walls are shared with the box,
    // and their parts in the modifier still get the overhang data that the dynamic speeds need. The
    // overhanging walls of the right half are printed with the overhang speeds of the modifier, those of
    // the left half with the bridge speed of the box.
    constexpr double bridge_speed   = 7.;
    constexpr double overhang_speed = 3.;
    TestConfig config = speed_modifier_test_config();
    config.print.items.opt("bridge_speed").set(bridge_speed);
    config.filament.at(0).items.opt("enable_dynamic_fan_speeds").set(false);
    Domain::Model model;
    Domain::ModelObject* object = model.add_object();
    object->name += "overhang.stl";
    add_box(*object, Vec3f(20.f, 10.f, 5.f), Vec3f::Zero());
    add_box(*object, Vec3f(20.f, 20.f, 5.f), Vec3f(0.f, 0.f, 5.f));
    Domain::ConfigOverrides& overrides = add_half_modifier(*object)->volume_settings.overrides;
    overrides.set("enable_dynamic_overhang_speeds", true);
    for (const char* option :
         {"overhang_speed_0", "overhang_speed_1", "overhang_speed_2", "overhang_speed_3"})
        overrides.set(option, FloatOrPercentage{overhang_speed});
    object->add_instance();
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::string gcode = Test::gcode(print);

    const PrintObject& print_object        = *print.objects().front();
    size_t tagged_paths_with_overhang_data = 0;
    for (const Layer* layer : print_object.layers()) {
        if (layer->bottom_z() < 4.9 || layer->bottom_z() > 5.5)
            continue;
        for (const LayerRegion* layerm : layer->regions())
            for (const ExtrusionEntity* entity : layerm->perimeters().flatten().entities)
                if (const auto* loop = dynamic_cast<const ExtrusionLoop*>(entity))
                    for (const ExtrusionPath& path : loop->paths)
                        if (path.attributes().speed_region && path.attributes().overhang_attributes)
                            ++tagged_paths_with_overhang_data;
    }
    CHECK(tagged_paths_with_overhang_data > 0);

    // The object is placed on the bed, the outline of the lower box is given by its external perimeter.
    Box box;
    for (const GCodeExtrusion& extrusion :
         with_speeds(extrusions_between(gcode, 2., 3.), {box_external_perimeter_speed}))
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 19.);
    const double z  = first_layer_above(print_object, 5.);
    int left_bridge = 0, left_overhang = 0, right_overhang = 0;
    for (const GCodeExtrusion& extrusion : extrusions_between(gcode, z - 0.01, z + 0.01)) {
        const Vec2d position = extrusion.middle() - box.min;
        if (position.y() < 12.)
            continue;
        if (position.x() < 8.5) {
            left_bridge += has_speed(extrusion, bridge_speed);
            left_overhang += has_speed(extrusion, overhang_speed);
        } else if (position.x() > 11.5) {
            right_overhang += has_speed(extrusion, overhang_speed);
        }
    }
    CHECK(left_bridge > 0);
    CHECK(left_overhang == 0);
    CHECK(right_overhang > 0);
}

TEST_CASE("A speed modifier keeps its infill speeds", "[Fill][SpeedModifier]")
{
    // The modifier over the right half of the box changes only the infill and top solid infill speeds. The fills
    // of both halves are generated together, and their parts in the right half are printed with the speeds of
    // the modifier.
    TestConfig config = speed_modifier_test_config();
    Domain::Model model;
    Domain::ModelVolume* modifier = add_box_with_half_modifier(model);
    modifier->volume_settings.overrides.set("infill_speed", modifier_infill_speed);
    modifier->volume_settings.overrides
        .set("top_solid_infill_speed", FloatOrPercentage{modifier_top_solid_infill_speed});
    Print print;
    Test::init_print(std::vector<Domain::TriangleMesh>{}, print, model, config);
    const std::string gcode = Test::gcode(print);

    const std::vector<GCodeExtrusion> middle = extrusions_between(gcode, 2., 3.);
    Box box;
    for (const GCodeExtrusion& extrusion : with_speeds(middle, {box_external_perimeter_speed}))
        box.merge(extrusion);
    REQUIRE(box.max.x() - box.min.x() > 19.);
    const double border = box.center_x();
    check_speeds_by_half(
        with_speeds(middle, {box_infill_speed, modifier_infill_speed}),
        border,
        box_infill_speed,
        modifier_infill_speed,
        1.
    );
    check_speeds_by_half(
        with_speeds(
            extrusions_between(gcode, 4.5, 5.1),
            {box_top_solid_infill_speed, modifier_top_solid_infill_speed}
        ),
        border,
        box_top_solid_infill_speed,
        modifier_top_solid_infill_speed,
        1.
    );
}

SCENARIO("A perimeter resting only on a part too thin to print overhangs", "[Perimeters]")
{
    // Two posts 10 x 10 x 8 mm, 60 mm apart, joined by a bar with a diamond cross-section (2 mm
    // high and wide) lying along X, its lower edge at z = bottom. The first layer of the bar is
    // one extrusion wide, and the layer below it holds only a sliver of the bar, too thin to be
    // printed. Over the gap the bar rests on nothing printed: it overhangs.
    const auto mesh = [](double bottom)
    {
        indexed_triangle_set its;
        for (const double x : {0., 70.}) {
            indexed_triangle_set post = Biz::Algorithms::TriangleMesh::its_make_cube(10., 10., 8.);
            for (stl_vertex& vertex : post.vertices)
                vertex.x() += float(x);
            Domain::its_merge(its, std::move(post));
        }
        indexed_triangle_set bar;
        // The cross-section: the lower edge, the side at y = 6, the upper edge, the side at y = 4.
        const std::array<Vec2f, 4> section{Vec2f{5.f, 0.f}, {6.f, 1.f}, {5.f, 2.f}, {4.f, 1.f}};
        for (const float x : {5.f, 75.f})
            for (const Vec2f& yz : section)
                bar.vertices.emplace_back(x, yz.x(), float(bottom) + yz.y());
        bar.indices = {
            {0, 2, 1},
            {0, 3, 2},
            {4, 5, 6},
            {4, 6, 7},
            {0, 1, 5},
            {0, 5, 4},
            {1, 2, 6},
            {1, 6, 5},
            {2, 3, 7},
            {2, 7, 6},
            {3, 0, 4},
            {3, 4, 7},
        };
        Domain::its_merge(its, std::move(bar));
        return Domain::TriangleMesh{std::move(its)};
    };
    // Lengths of the perimeters and of the overhang perimeters over the gap, on the layer at z.
    const auto lengths_over_gap = [](const std::string& gcode, double z)
    {
        std::vector<std::tuple<std::string, double, double>> lines; // role, x of the middle, length
        double left_edge = std::numeric_limits<double>::max();
        std::string role;
        GCodeReader parser;
        parser.parse_buffer(
            gcode,
            [&](GCodeReader& self, const GCodeReader::GCodeLine& line)
            {
                if (const std::string_view comment = line.comment(); comment.starts_with("TYPE:"))
                    role = std::string(comment.substr(5));
                else if (line.cmd_is("G1")
                         && std::abs(self.z() - z) < EPSILON
                         && line.extruding(self)
                         && line.dist_XY(self) > 0)
                {
                    left_edge = std::min({left_edge, double(self.x()), double(line.new_X(self))});
                    lines.emplace_back(
                        role,
                        0.5 * (self.x() + line.new_X(self)),
                        line.dist_XY(self)
                    );
                }
            }
        );
        std::pair<double, double> out{0., 0.};
        for (const auto& [line_role, x, length] : lines) {
            if (x - left_edge < 12. || x - left_edge > 68.)
                continue;
            if (line_role == "Overhang perimeter")
                out.second += length;
            else if (line_role == "Perimeter" || line_role == "External perimeter")
                out.first += length;
        }
        return out;
    };

    TestConfig config;
    config.print.items.opt("skirts").set(0);
    config.print.items.opt("layer_height").set(0.2);
    config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
    config.print.items.opt("overhangs").set(true);
    config.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Arachne);

    WHEN("the layer below the first layer of the bar holds a sliver 0.03 mm wide")
    {
        // Layers are sliced in their middle: the layer at 6.2 at 6.1, where the bar is 0.03 mm
        // wide, the layer at 6.4 at 6.3, where it is 0.43 mm wide.
        const auto [perimeter, overhang] =
            lengths_over_gap(Slic3r::Test::slice({mesh(6.085)}, config), 6.4);
        INFO(perimeter << " mm of perimeters, " << overhang << " mm of overhang perimeters");
        THEN("the bar is an overhang perimeter over the gap")
        {
            CHECK(overhang > 0.8 * 56.);
            CHECK(perimeter < 0.1 * 56.);
        }
    }
    WHEN("the layer below holds a sliver 0.13 mm wide, just above the minimum feature size")
    {
        // The minimum feature size is 25 % of the nozzle, 0.1 mm: Arachne prints this sliver. The
        // layer at 6.2 is sliced at 6.1, where the bar is 0.13 mm wide.
        const auto [perimeter, overhang] =
            lengths_over_gap(Slic3r::Test::slice({mesh(6.035)}, config), 6.4);
        INFO(perimeter << " mm of perimeters, " << overhang << " mm of overhang perimeters");
        THEN("the bar is mostly a plain perimeter over the gap")
        {
            CHECK(perimeter > 0.8 * 56.);
            CHECK(overhang < 0.5 * perimeter);
        }
    }
    WHEN("the layer below holds a printed line of the bar")
    {
        // The layer at 6.2 sliced at 6.1, where the bar is 0.43 mm wide, the layer at 6.4 at 6.3,
        // where it is 0.83 mm wide.
        const auto [perimeter, overhang] =
            lengths_over_gap(Slic3r::Test::slice({mesh(5.885)}, config), 6.4);
        INFO(perimeter << " mm of perimeters, " << overhang << " mm of overhang perimeters");
        THEN("the bar is mostly a plain perimeter over the gap")
        {
            CHECK(perimeter > 0.8 * 56.);
            CHECK(overhang < 0.5 * perimeter);
        }
    }
}

SCENARIO("An open Arachne line does not end in the air over a gap", "[Perimeters][Arachne]")
{
    // A part of a bar lying on posts at z 6, 0.4 mm thick unless given, from x0 to x1 along X and centred on y, narrowing
    // from width0 to width1. Arachne prints a bar 1.3 mm wide with a loop around it and a single wall in its middle. Where the bar
    // narrows, the middle wall ends where the bar gets too narrow for it.
    struct Bar
    {
        float x0;
        float x1;
        float width0;
        float width1;
        float height = 0.4f;
        float y      = 5.f;
    };

    // Posts 8 mm wide along X and 6 mm high, starting at the given x, and the bars lying on them.
    const auto mesh = [](const std::vector<float>& posts, const std::vector<Bar>& bars)
    {
        indexed_triangle_set its;
        for (const float x : posts) {
            indexed_triangle_set post = Biz::Algorithms::TriangleMesh::its_make_cube(8., 10., 6.);
            for (stl_vertex& vertex : post.vertices)
                vertex.x() += x;
            Domain::its_merge(its, std::move(post));
        }
        // Unit cubes stretched into the parts of the bar, which keeps their triangles oriented.
        for (const Bar& bar : bars) {
            indexed_triangle_set part = Biz::Algorithms::TriangleMesh::its_make_cube(1., 1., 1.);
            for (stl_vertex& vertex : part.vertices) {
                const float width = vertex.x() < 0.5f ? bar.width0 : bar.width1;
                vertex            = stl_vertex{
                    bar.x0 + (bar.x1 - bar.x0) * vertex.x(),
                    bar.y + (vertex.y() - 0.5f) * width,
                    6.f + bar.height * vertex.z()
                };
            }
            Domain::its_merge(its, std::move(part));
        }
        return Domain::TriangleMesh{std::move(its)};
    };

    struct Lengths
    {
        // The overhangs at both ends of the open lines which have a supported part, the longest of them.
        std::vector<double> tails;
        double longest_tail = 0.;
        // The supported and the overhanging parts of the open lines.
        double open_supported = 0.;
        double open_overhang  = 0.;
        // The overhanging parts of the loops.
        double loop_overhang = 0.;
        // Whether every path of an open line starts where the previous one ends.
        bool chained = true;
        // The open lines, path by path: role, length and the x of the ends, for the messages.
        std::string open_lines;
    };

    // The perimeters of the first layer of the bars, the 31st layer of the object above a raft, at z 6.2 without one.
    const auto lengths =
        [&mesh](const std::vector<float>& posts, const std::vector<Bar>& bars, TestConfig config)
    {
        config.print.items.opt("skirts").set(0);
        config.print.items.opt("layer_height").set(0.2);
        config.print.items.opt("first_layer_height").set(FloatOrPercentage{0.2});
        config.print.items.opt("perimeters").set(2);
        config.print.items.opt("perimeter_extrusion_width").set(FloatOrPercentage{0.45});
        config.print.items.opt("external_perimeter_extrusion_width").set(FloatOrPercentage{0.45});
        config.print.items.opt("overhangs").set(true);
        Print print;
        Test::init_and_process_print({mesh(posts, bars)}, print, config);
        const PrintObject& object = *print.objects().front();
        REQUIRE(object.layers().size() > 30);
        const Layer& layer = *object.layers()[30];
        REQUIRE(std::abs(layer.print_z - layer.height - object.layers()[29]->print_z) < EPSILON);
        Lengths out;
        for (const LayerRegion* layerm : layer.regions())
            for (const ExtrusionEntity* entity : layerm->perimeters().flatten().entities)
                if (const auto* line = dynamic_cast<const ExtrusionMultiPath*>(entity)) {
                    const auto is_overhang = [](const ExtrusionPath& path)
                    { return path.role().is_bridge(); };
                    double tail_start = 0.;
                    double tail_end   = 0.;
                    for (auto it = line->paths.begin(); it != line->paths.end() && is_overhang(*it);
                         ++it)
                        tail_start += unscaled(it->length());
                    for (auto it = line->paths.rbegin();
                         it != line->paths.rend() && is_overhang(*it);
                         ++it)
                        tail_end += unscaled(it->length());
                    if (std::any_of(
                            line->paths.begin(),
                            line->paths.end(),
                            [&](const ExtrusionPath& path) { return !is_overhang(path); }
                        ))
                    {
                        out.tails.push_back(tail_start);
                        out.tails.push_back(tail_end);
                        out.longest_tail = std::max({out.longest_tail, tail_start, tail_end});
                    }
                    for (auto it = std::next(line->paths.begin()); it != line->paths.end(); ++it)
                        if (std::prev(it)->last_point() != it->first_point())
                            out.chained = false;
                    std::ostringstream description;
                    description << "\n  line:";
                    for (const ExtrusionPath& path : line->paths) {
                        (is_overhang(path) ? out.open_overhang : out.open_supported) +=
                            unscaled(path.length());
                        description
                            << (is_overhang(path) ? " overhang " : " supported ")
                            << unscaled(path.length())
                            << " mm x "
                            << unscaled(path.first_point().x())
                            << ".."
                            << unscaled(path.last_point().x());
                    }
                    out.open_lines += description.str();
                } else if (const auto* loop = dynamic_cast<const ExtrusionLoop*>(entity)) {
                    for (const ExtrusionPath& path : loop->paths)
                        if (path.role().is_bridge())
                            out.loop_overhang += unscaled(path.length());
                }
        return out;
    };
    const auto print_lengths = [](const Lengths& l)
    {
        std::ostringstream out;
        out
            << "longest tail "
            << l.longest_tail
            << " mm, open lines "
            << l.open_supported
            << " mm supported and "
            << l.open_overhang
            << " mm overhanging, loops "
            << l.loop_overhang
            << " mm overhanging"
            << (l.chained ? "" : ", an open line broken")
            << l.open_lines;
        return out.str();
    };

    // The default, manual support only, without any enforcers.
    TestConfig arachne;
    arachne.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Arachne);
    // The support is not in the lower slices: with automatic support, the tails are left as they are.
    TestConfig arachne_with_support = arachne;
    arachne_with_support.print.items.opt("support_material").set(Domain::SupportMode::Everywhere);

    // Two posts 10 mm apart, joined by a bar 1.3 mm wide over the left post, narrowing over the gap to 0.7 mm at the
    // right post. Its middle wall starts on the left post and ends over the gap, between the sides of the loop.
    const std::vector<float> two_posts{0.f, 18.f};
    const std::vector<Bar> narrowing_bar{{0.f, 9.f, 1.3f, 1.3f}, {8.9f, 26.f, 1.3f, 0.7f}};

    GIVEN("a bar 1.3 mm wide over the left post, narrowing to 0.7 mm over the gap")
    {
        const Lengths with_support = lengths(two_posts, narrowing_bar, arachne_with_support);
        const Lengths without      = lengths(two_posts, narrowing_bar, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("with support, the middle wall runs out over the gap")
        {
            REQUIRE(with_support.longest_tail > 2.);
        }
        THEN("without support, its tail is cut back to about an extrusion width")
        {
            CHECK(without.longest_tail < 0.6);
            CHECK(without.chained);
        }
        THEN("the supported parts of the lines and the loops bridging the gap stay")
        {
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
            CHECK(std::abs(without.loop_overhang - with_support.loop_overhang) < 0.01);
            CHECK(without.loop_overhang > 2. * 0.9 * 10.);
        }
    }
    GIVEN("the same bar with the support enforced in the first layers")
    {
        TestConfig enforced_below = arachne;
        enforced_below.print.items.opt("support_material_enforce_layers").set(5);
        TestConfig enforced_here = arachne;
        enforced_here.print.items.opt("support_material_enforce_layers").set(40);
        const Lengths below = lengths(two_posts, narrowing_bar, enforced_below);
        const Lengths here  = lengths(two_posts, narrowing_bar, enforced_here);
        INFO("enforced in 5 layers: " << print_lengths(below));
        INFO("enforced in 40 layers: " << print_lengths(here));
        THEN("the tail is cut back above the enforced layers and kept in them")
        {
            CHECK(below.longest_tail < 0.6);
            CHECK(here.longest_tail > 2.);
        }
    }
    GIVEN(
        "the same bar on a raft of 3 layers, with the support enforced in the first 30 or 31 layers of the object"
    )
    {
        // The enforced layers are counted above the raft, as the support counts them. The bar starts at layer 30.
        TestConfig enforced_below = arachne;
        enforced_below.print.items.opt("raft_layers").set(3);
        enforced_below.print.items.opt("support_material_enforce_layers").set(30);
        TestConfig enforced_here = enforced_below;
        enforced_here.print.items.opt("support_material_enforce_layers").set(31);
        const Lengths below = lengths(two_posts, narrowing_bar, enforced_below);
        const Lengths here  = lengths(two_posts, narrowing_bar, enforced_here);
        INFO("enforced in 30 layers: " << print_lengths(below));
        INFO("enforced in 31 layers: " << print_lengths(here));
        THEN(
            "the tail is cut back in the layer above the enforced ones and kept in the last enforced one"
        )
        {
            CHECK(below.longest_tail < 0.6);
            CHECK(here.longest_tail > 2.);
        }
    }
    GIVEN(
        "a bar on a post in the middle, narrowing from 1.5 to 0.7 mm towards both of its free ends"
    )
    {
        // 1.5 mm, as a bar of 1.3 mm over only 8 mm may get two wider beads instead of three.
        const std::vector<float> middle_post{9.f};
        const std::vector<Bar>
            bar{{0.f, 9.1f, 0.7f, 1.5f}, {9.f, 17.f, 1.5f, 1.5f}, {16.9f, 26.f, 1.5f, 0.7f}};
        const Lengths with_support = lengths(middle_post, bar, arachne_with_support);
        const Lengths without      = lengths(middle_post, bar, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN(
            "the middle wall has a free tail at both ends, both are cut back and the line stays continuous"
        )
        {
            REQUIRE(with_support.tails.size() == 2);
            CHECK(with_support.tails[0] > 2.);
            CHECK(with_support.tails[1] > 2.);
            REQUIRE(without.tails.size() == 2);
            CHECK(without.tails[0] < 0.6);
            CHECK(without.tails[1] < 0.6);
            CHECK(without.chained);
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
        }
    }
    GIVEN("a bar 1.3 mm wide, whose middle wall reaches both posts")
    {
        const std::vector<Bar> bar{{0.f, 26.f, 1.3f, 1.3f}};
        const Lengths with_support = lengths(two_posts, bar, arachne_with_support);
        const Lengths without      = lengths(two_posts, bar, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("the middle wall still bridges the gap")
        {
            CHECK(without.open_overhang > 0.9 * 10.);
            CHECK(std::abs(without.open_overhang - with_support.open_overhang) < 0.01);
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
        }
    }
    GIVEN("a bar whose middle wall lies only over the gap, without any supported part")
    {
        // 0.9 mm wide over the posts, too narrow for a middle wall, widening to 1.5 mm in the middle of the gap.
        const std::vector<Bar> bar{
            {0.f, 9.5f, 0.9f, 0.9f},
            {9.4f, 13.f, 0.9f, 1.5f},
            {12.9f, 16.6f, 1.5f, 0.9f},
            {16.5f, 26.f, 0.9f, 0.9f}
        };
        const Lengths with_support = lengths(two_posts, bar, arachne_with_support);
        const Lengths without      = lengths(two_posts, bar, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("the middle wall is kept whole")
        {
            REQUIRE(with_support.open_supported < 0.01);
            REQUIRE(with_support.open_overhang > 2.);
            CHECK(std::abs(without.open_overhang - with_support.open_overhang) < 0.01);
            CHECK(without.open_supported < 0.01);
        }
    }
    GIVEN("a lone fin 0.5 mm wide and 2 mm high on a block, protruding 3 mm past its edge")
    {
        // A single bead without any other line beside it. The layer above would take a cut tail as supported and
        // print it over nothing.
        const std::vector<float> block{0.f};
        const std::vector<Bar> fin{{2.f, 11.f, 0.5f, 0.5f, 2.f}};
        const Lengths with_support = lengths(block, fin, arachne_with_support);
        const Lengths without      = lengths(block, fin, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("its overhanging tail is kept as on master")
        {
            REQUIRE(with_support.longest_tail > 2.);
            CHECK(std::abs(without.longest_tail - with_support.longest_tail) < 0.01);
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
        }
    }
    GIVEN("a comb of three such fins at a pitch of 0.8 mm, joined on the block")
    {
        // The fins beside a fin hang in the air as well and do not hold it: the layer above would print the cut tail
        // of the middle fin over nothing.
        const std::vector<float> block{0.f};
        const std::vector<Bar> comb{
            {2.f, 4.f, 2.6f, 2.6f, 2.f, 5.f},
            {2.f, 11.f, 0.5f, 0.5f, 2.f, 4.2f},
            {2.f, 11.f, 0.5f, 0.5f, 2.f, 5.f},
            {2.f, 11.f, 0.5f, 0.5f, 2.f, 5.8f}
        };
        const Lengths with_support = lengths(block, comb, arachne_with_support);
        const Lengths without      = lengths(block, comb, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("their overhanging tails are kept as on master")
        {
            REQUIRE(with_support.longest_tail > 2.);
            CHECK(std::abs(without.open_overhang - with_support.open_overhang) < 0.01);
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
        }
    }
    GIVEN(
        "such a fin beside a wall 3 mm wide, 0.3 mm apart and joined on the block, both protruding 3 mm"
    )
    {
        // The wall is on one side of the fin only.
        const std::vector<float> block{0.f};
        const std::vector<Bar> fin_and_wall{
            {2.f, 4.f, 3.8f, 3.8f, 2.f, 6.65f},
            {2.f, 11.f, 0.5f, 0.5f, 2.f, 5.f},
            {2.f, 11.f, 3.f, 3.f, 2.f, 7.05f}
        };
        const Lengths with_support = lengths(block, fin_and_wall, arachne_with_support);
        const Lengths without      = lengths(block, fin_and_wall, arachne);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("the tail of the fin is kept as on master")
        {
            REQUIRE(with_support.longest_tail > 2.);
            CHECK(std::abs(without.open_overhang - with_support.open_overhang) < 0.01);
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
        }
    }
    GIVEN("the classic perimeter generator")
    {
        TestConfig classic = arachne;
        classic.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Classic);
        TestConfig classic_with_support = arachne_with_support;
        classic_with_support.print.items.opt("perimeter_generator")
            .set(Domain::PerimeterGeneratorType::Classic);
        const Lengths with_support = lengths(two_posts, narrowing_bar, classic_with_support);
        const Lengths without      = lengths(two_posts, narrowing_bar, classic);
        INFO("with support: " << print_lengths(with_support));
        INFO("without support: " << print_lengths(without));
        THEN("its perimeters are the same with and without support")
        {
            CHECK(std::abs(without.open_supported - with_support.open_supported) < 0.01);
            CHECK(std::abs(without.open_overhang - with_support.open_overhang) < 0.01);
            CHECK(std::abs(without.loop_overhang - with_support.loop_overhang) < 0.01);
            CHECK(without.loop_overhang > 2. * 0.9 * 10.);
        }
    }
}

TEST_CASE(
    "Switching the automatic support recomputes the perimeters only if it keeps the overhang tails",
    "[Perimeters][PrintApply]"
)
{
    // The Arachne perimeters keep the overhanging tails of their open lines in all layers with automatic support and
    // in the enforced support layers otherwise, and cut them back above.
    TestConfig config;
    config.print.items.opt("perimeter_generator").set(Domain::PerimeterGeneratorType::Arachne);
    config.print.items.opt("overhangs").set(true);
    Print print;
    Domain::Model model;
    Test::init_print({Test::TestMesh::cube_20x20x20}, print, model, config);
    print.process();
    const PrintObject& object = *print.objects().front();
    REQUIRE(object.is_step_done(posPerimeters));

    const auto apply = [&](const Domain::SupportMode support, const int enforce_layers)
    {
        print.process();
        config.print.items.opt("support_material").set(support);
        config.print.items.opt("support_material_enforce_layers").set(enforce_layers);
        Test::update_print(print, model, config);
        return object.is_step_done(posPerimeters);
    };
    // From manual support only to none: cut back in all layers in both.
    CHECK(apply(Domain::SupportMode::None, 0));
    // To automatic support: kept in all layers.
    CHECK(!apply(Domain::SupportMode::Everywhere, 0));
    // With enforced layers too: still kept in all layers.
    CHECK(apply(Domain::SupportMode::Everywhere, 3));
    // Enforced layers only: kept in 3 layers.
    CHECK(!apply(Domain::SupportMode::None, 3));
    // Manual support with the same enforced layers: kept in the same 3 layers.
    CHECK(apply(Domain::SupportMode::EnforcersOnly, 3));
    // More enforced layers: kept in more layers.
    CHECK(!apply(Domain::SupportMode::EnforcersOnly, 5));
    // Neither: cut back in all layers.
    CHECK(!apply(Domain::SupportMode::EnforcersOnly, 0));
}
