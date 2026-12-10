// Throwaway benchmark for #699 r1 (not committed): the cost of one step of a rotate/scale/Z move
// of a tall object on the CORE One, i.e. a cache miss of its gantry zones, before and after the
// single-pass hulls, at 82k, 328k and 1.3M triangles. Best of 5.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Directories.hpp"
#include "libslic3r/SequentialClearance.hpp"
#include "test_data.hpp"

using namespace Slic3r;
using namespace Test;

namespace {

double best_ms(const std::function<void()>& run)
{
    double best = 1e30;
    for (int i = 0; i < 5; ++i) {
        const auto start = std::chrono::steady_clock::now();
        run();
        const auto end = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double, std::milli>(end - start).count());
    }
    return best;
}

} // namespace

TEST_CASE("bench 699 gantry zones", "[.][bench699]")
{
    const std::string previous = resources_dir();
    set_resources_dir((std::filesystem::path{TEST_DATA_DIR} / ".." / ".." / "resources").string());
    TestConfig config;
    config.printer.items.opt("printer_model").set(std::string{"COREONE"});
    config.printer.items.opt("printer_notes").set(std::string{});
    config.printer.items.opt("bed_shape")
        .set(std::vector<Vec2d>{{0., 0.}, {250., 0.}, {250., 220.}, {0., 220.}});
    config.print.items.opt("complete_objects").set(true);
    const SequentialClearanceShape shape = sequential_clearance_shape(config);
    REQUIRE(shape.higher_slices.size() == 5);
    std::vector<coord_t> heights;
    for (const SequentialGantrySlice& slice : shape.higher_slices) {
        heights.push_back(slice.height);
    }

    std::printf(
        "triangles | nozzle hull | before: 5 hulls | after: 1-pass hulls | 5 zones | before total | after total | fill+edges (3 owners)\n"
    );
    for (const double fa : {0.02194, 0.01097, 0.005485}) {
        Domain::Model model;
        Domain::ModelObject* object = model.add_object();
        Biz::Algorithms::ModelObject::add_volume(
            object,
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::its_make_sphere(25., fa)}
        );
        Domain::ModelInstance& instance = *object->add_instance();
        // A sphere stretched to 180 mm, tilted a little, standing on the bed.
        instance.set_scaling_factor(Vec3d{1., 1., 3.6});
        instance.set_rotation(Vec3d{0.05, 0.03, 0.4});
        instance.set_offset(Vec3d{125., 110., 90.});
        const std::size_t triangles = object->volumes.front()->mesh().its.indices.size();

        const double nozzle = best_ms([&] { sequential_clearance_hull(instance); });
        const double before_hulls = best_ms(
            [&]
            {
                for (const coord_t h : heights) {
                    sequential_clearance_hull(instance, h);
                }
            }
        );
        const double after_hulls = best_ms([&] { sequential_clearance_hulls(instance, heights); });
        const std::vector<Domain::Polygon> hulls = sequential_clearance_hulls(instance, heights);
        for (std::size_t i = 0; i < heights.size(); ++i) {
            REQUIRE(hulls[i] == sequential_clearance_hull(instance, heights[i]));
        }
        std::vector<Domain::Polygons> zones;
        const double zone_ms = best_ms(
            [&]
            {
                zones.clear();
                for (std::size_t i = 0; i < heights.size(); ++i) {
                    zones.push_back(sequential_gantry_zone(hulls[i], shape.higher_slices[i], shape.plate));
                }
            }
        );
        // What the plater does at each step of any move with three owners on the bed: the union of
        // all zones within the plate, and the edges of each zone (the work of
        // sequential_gantry_zones_fill() and sequential_gantry_zone_edges()).
        using namespace Biz::Algorithms::ClipperUtils;
        const double fill_ms = best_ms(
            [&]
            {
                Domain::Polygons all;
                for (int owner = 0; owner < 3; ++owner) {
                    for (const Domain::Polygons& zone : zones) {
                        for (Domain::Polygon polygon : zone) {
                            for (Domain::Point& point : polygon.points) {
                                point.x() += scaled(40. * owner);
                            }
                            all.push_back(std::move(polygon));
                        }
                    }
                }
                intersection_ex(union_(all), Domain::Polygons{shape.plate});
                for (int owner = 0; owner < 3; ++owner) {
                    for (const Domain::Polygons& zone : zones) {
                        intersection_ex(
                            diff_ex(expand(zone, float(scaled(0.3))), shrink(zone, float(scaled(0.3)))),
                            Domain::Polygons{shape.plate}
                        );
                    }
                }
            }
        );
        std::printf(
            "%zu | %.1f | %.1f | %.1f | %.1f | %.1f | %.1f | %.1f\n",
            triangles,
            nozzle,
            before_hulls,
            after_hulls,
            zone_ms,
            before_hulls + zone_ms,
            after_hulls + zone_ms,
            fill_ms
        );
    }
    set_resources_dir(previous);
}
