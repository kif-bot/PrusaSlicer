#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Slic3r/App/Plater/SequentialClearance.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/ExPolygon.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

using namespace Slic3r;
using App::Plater::is_sequential_printer;
using App::Plater::sequential_clearance_beds;
using App::Plater::sequential_clearance_shape_around;
using App::Plater::sequential_gantry_zone_edges;
using App::Plater::sequential_gantry_zone_owners;
using App::Plater::sequential_gantry_zones;
using App::Plater::sequential_gantry_zones_fill;
using App::Plater::sequential_offset_on_bed;
using App::Plater::sequential_print_numbers;
using App::Plater::SequentialClearanceBed;
using App::Plater::SequentialClearanceCache;
using App::Plater::SequentialClearanceOther;
using App::Plater::SequentialPlacedZones;
using App::Plater::SequentialPrintNumbers;

namespace {

/**
 * @brief A new project with the test printer, complete_objects on and three boxes A, B, C on
 * its first bed, in this model order.
 */
struct SequentialProjectFixture
{
    SequentialProjectFixture()
    {
        Biz::Platform::PlatformServices::instance().set_job_manager(
            std::make_unique<Biz::Platform::JobManager::JobManager>(dispatcher)
        );
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_id       = project_interactor.new_project();
        project          = &workbench.project(project_id);
        config_container = &project_interactor.selected_config_container();
        set_complete_objects(true);

        a = add_box();
        b = add_box();
        c = add_box();
    }

    ~SequentialProjectFixture()
    {
        dispatcher.close();
    }

    void set_complete_objects(const bool enable)
    {
        Domain::Preset::SelectedPreset& preset{config_container->mutable_selected_preset()};
        Domain::ConfigPack config{preset.config()};
        std::get<Domain::ConfigPackFDM>(config).print.items.opt("complete_objects").set(enable);
        preset = Domain::Preset::SelectedPreset::make(preset.metadata(), config);
    }

    Domain::ModelInstance* add_box()
    {
        const Domain::ElementRefs refs{scene_interactor.new_object_from_mesh(
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::make_cube(20., 20., 10.)}
        )};
        REQUIRE(refs.size() == 1);
        Domain::ModelInstance* instance{
            project->find_instance_by_id(refs.front().object_id, refs.front().instance_id)
        };
        REQUIRE(instance);
        return instance;
    }

    Domain::BedInstance& first_bed()
    {
        return *config_container->bed_instances().front();
    }

    static Domain::ElementRef ref(const Domain::ModelInstance* instance)
    {
        return Domain::ElementRef{instance->get_object()->id().id, instance->id().id};
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Biz::Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    Domain::SelectionId project_id{0};
    Domain::Project* project{nullptr};
    Domain::ConfigContainer* config_container{nullptr};
    Domain::ModelInstance* a{nullptr};
    Domain::ModelInstance* b{nullptr};
    Domain::ModelInstance* c{nullptr};
};

using Numbers = std::vector<std::pair<const Domain::ModelInstance*, std::size_t>>;

} // namespace

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential print numbers follow the print order of each bed",
    "[SequentialClearance]"
)
{
    REQUIRE(first_bed().model_instances.size() == 3);
    CHECK(is_sequential_printer(*config_container));
    CHECK(sequential_print_numbers(*project) == Numbers{{a, 1}, {b, 2}, {c, 3}});

    SECTION("The numbers follow the model order")
    {
        scene_interactor.reorder_objects(
            {c->get_object()->id().id, a->get_object()->id().id, b->get_object()->id().id}
        );
        CHECK(sequential_print_numbers(*project) == Numbers{{c, 1}, {a, 2}, {b, 3}});
    }

    SECTION("Each bed counts on its own")
    {
        Domain::BedInstance& second_bed = config_container->add_bed_instance();
        std::erase(first_bed().model_instances, a);
        std::erase(first_bed().model_instances, c);
        second_bed.model_instances = {c, a};
        // The second bed prints A before C, the first bed shows no number for B alone.
        CHECK(sequential_print_numbers(*project) == Numbers{{a, 1}, {c, 2}});
    }

    SECTION("An unprintable instance has no number")
    {
        b->printable = false;
        CHECK(sequential_print_numbers(*project) == Numbers{{a, 1}, {c, 2}});
    }

    SECTION("Without complete_objects there are no numbers")
    {
        set_complete_objects(false);
        CHECK_FALSE(is_sequential_printer(*config_container));
        CHECK(sequential_print_numbers(*project).empty());
    }
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential print numbers are computed again only when their input changed",
    "[SequentialClearance]"
)
{
    SequentialPrintNumbers cache;
    CHECK(cache.numbers(*project) == Numbers{{a, 1}, {b, 2}, {c, 3}});
    // Every frame asks again; nothing changed.
    CHECK(cache.numbers(*project) == Numbers{{a, 1}, {b, 2}, {c, 3}});
    CHECK(cache.computations() == 1);

    SECTION("Reordering the objects")
    {
        scene_interactor.reorder_objects(
            {c->get_object()->id().id, a->get_object()->id().id, b->get_object()->id().id}
        );
        CHECK(cache.numbers(*project) == Numbers{{c, 1}, {a, 2}, {b, 3}});
        CHECK(cache.computations() == 2);
    }

    SECTION("Making an instance unprintable")
    {
        b->printable = false;
        CHECK(cache.numbers(*project) == Numbers{{a, 1}, {c, 2}});
        CHECK(cache.computations() == 2);
    }

    SECTION("Moving an instance to another bed")
    {
        Domain::BedInstance& second_bed = config_container->add_bed_instance();
        std::erase(first_bed().model_instances, c);
        second_bed.model_instances = {c};
        CHECK(cache.numbers(*project) == Numbers{{a, 1}, {b, 2}});
        CHECK(cache.computations() == 2);
    }

    SECTION("Turning complete_objects off")
    {
        set_complete_objects(false);
        CHECK(cache.numbers(*project).empty());
        CHECK(cache.computations() == 2);
    }
}

TEST_CASE(
    "Sequential clearance shape around an instance follows the print order",
    "[SequentialClearance]"
)
{
    const Domain::Polygon nozzle{{-3, -4}, {2, -4}, {2, 1}, {-3, 1}};
    const Domain::Polygon reversed{{3, 4}, {-2, 4}, {-2, -1}, {3, -1}};
    const SequentialClearanceShape printer{.nozzle_polygons = {nozzle}, .radius = 10.};
    const Domain::ModelInstance* const none = nullptr;

    // A moving instance printed after the other one stays out of the zone of the slice.
    CHECK(
        sequential_clearance_shape_around(printer, {none, true, false}).nozzle_polygons
        == std::vector<Domain::Polygon>{nozzle}
    );
    // One printed before it stays out of the zone of the reversed slice.
    CHECK(
        sequential_clearance_shape_around(printer, {none, false, true}).nozzle_polygons
        == std::vector<Domain::Polygon>{reversed}
    );
    CHECK(
        sequential_clearance_shape_around(printer, {none, true, true}).nozzle_polygons
        == std::vector<Domain::Polygon>{nozzle, reversed}
    );
    // The clearance radius is the same both ways.
    const SequentialClearanceShape radius{.radius = 10.};
    CHECK(sequential_clearance_shape_around(radius, {none, false, true}) == radius);
    CHECK(sequential_clearance_shape_around(radius, {none, true, true}) == radius);
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential clearance is shown around the other instances of the moved one's bed",
    "[SequentialClearance]"
)
{
    const std::vector<SequentialClearanceBed> beds = sequential_clearance_beds(*project, {ref(b)});
    REQUIRE(beds.size() == 1);
    CHECK(beds.front().printer == config_container);
    CHECK(beds.front().bed == &first_bed());
    // A is printed before the moved B, C after it.
    using Others = std::vector<SequentialClearanceOther>;
    CHECK(
        beds.front().others
        == Others{
            {.instance = a, .printed_before = true, .printed_after = false},
            {.instance = c, .printed_before = false, .printed_after = true}
        }
    );

    SECTION("A reference to an object moves all its instances")
    {
        CHECK(
            sequential_clearance_beds(*project, {Domain::ElementRef{a->get_object()->id().id}})
                .front()
                .others
            == Others{
                {.instance = b, .printed_before = false, .printed_after = true},
                {.instance = c, .printed_before = false, .printed_after = true}
            }
        );
    }

    SECTION("An instance printed between moved ones is printed both before and after")
    {
        CHECK(
            sequential_clearance_beds(*project, {ref(a), ref(c)}).front().others
            == Others{{.instance = b, .printed_before = true, .printed_after = true}}
        );
    }

    SECTION("A moved instance partly off the bed keeps its place in the print order")
    {
        std::erase(first_bed().model_instances, b);
        first_bed().colliding_instances.insert(b);
        const std::vector<SequentialClearanceBed> colliding =
            sequential_clearance_beds(*project, {ref(b)});
        REQUIRE(colliding.size() == 1);
        CHECK(
            colliding.front().others
            == Others{
                {.instance = a, .printed_before = true, .printed_after = false},
                {.instance = c, .printed_before = false, .printed_after = true}
            }
        );
    }

    SECTION("An unprintable instance dragged alone shows no clearance")
    {
        // A does not print, so it cannot collide with B or C.
        a->printable = false;
        CHECK(sequential_clearance_beds(*project, {ref(a)}).empty());
    }

    SECTION("Only the printable moved instances decide the print order")
    {
        // A and C move, A does not print: B is printed before C only.
        a->printable = false;
        const std::vector<SequentialClearanceBed> mixed =
            sequential_clearance_beds(*project, {ref(a), ref(c)});
        REQUIRE(mixed.size() == 1);
        CHECK(
            mixed.front().others
            == Others{{.instance = b, .printed_before = true, .printed_after = false}}
        );
    }

    SECTION("An instance on another bed has no clearance with the first bed")
    {
        Domain::BedInstance& second_bed = config_container->add_bed_instance();
        std::erase(first_bed().model_instances, c);
        second_bed.model_instances = {c};
        const std::vector<SequentialClearanceBed> second =
            sequential_clearance_beds(*project, {ref(c)});
        REQUIRE(second.size() == 1);
        CHECK(second.front().bed == &second_bed);
        CHECK(second.front().others.empty());
    }

    SECTION("Without complete_objects nothing is shown")
    {
        set_complete_objects(false);
        CHECK(sequential_clearance_beds(*project, {ref(b)}).empty());
    }
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential gantry zones are shown around the moved instances printed before others",
    "[SequentialClearance]"
)
{
    using Instances = std::vector<const Domain::ModelInstance*>;

    // B is printed before C: B would trap C.
    CHECK(sequential_clearance_beds(*project, {ref(b)}).front().trapping == Instances{b});
    // C is printed last.
    CHECK(sequential_clearance_beds(*project, {ref(c)}).front().trapping.empty());
    // A is printed before B; C, moved with it, does not count.
    CHECK(sequential_clearance_beds(*project, {ref(a), ref(c)}).front().trapping == Instances{a});
    // All instances of an object.
    CHECK(
        sequential_clearance_beds(*project, {Domain::ElementRef{a->get_object()->id().id}})
            .front()
            .trapping
        == Instances{a}
    );

    SECTION("The trapping instances follow the model order")
    {
        // C, A and B in this order; C and A move, both printed before B.
        scene_interactor.reorder_objects(
            {c->get_object()->id().id, a->get_object()->id().id, b->get_object()->id().id}
        );
        CHECK(
            sequential_clearance_beds(*project, {ref(a), ref(c)}).front().trapping
            == Instances{c, a}
        );
    }

    SECTION("An unprintable moved instance traps nothing")
    {
        a->printable = false;
        CHECK(
            sequential_clearance_beds(*project, {ref(a), ref(b)}).front().trapping == Instances{b}
        );
    }

    SECTION("An instance on another bed is not trapped")
    {
        Domain::BedInstance& second_bed = config_container->add_bed_instance();
        std::erase(first_bed().model_instances, c);
        second_bed.model_instances = {c};
        CHECK(sequential_clearance_beds(*project, {ref(b)}).front().trapping.empty());
    }
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential gantry zones are owned by the instances printed before others",
    "[SequentialClearance]"
)
{
    using Instances = std::vector<const Domain::ModelInstance*>;

    // B moves: A is printed before it, B traps C.
    CHECK(
        sequential_gantry_zone_owners(sequential_clearance_beds(*project, {ref(b)}).front())
        == Instances{a, b}
    );
    // A moves: it traps B and C, printed after it.
    CHECK(
        sequential_gantry_zone_owners(sequential_clearance_beds(*project, {ref(a)}).front())
        == Instances{a}
    );
    // C moves: A and B are printed before it, C traps nothing.
    CHECK(
        sequential_gantry_zone_owners(sequential_clearance_beds(*project, {ref(c)}).front())
        == Instances{a, b}
    );
}

namespace {

// A gantry model with a box slice at 5 mm and a convex slice at 15 mm, on a plate of 250 x 210.
SequentialClearanceShape gantry_shape()
{
    using Biz::Algorithms::Scaling::scaled;
    const auto rectangle = [](const double x0, const double y0, const double x1, const double y1)
    {
        return Domain::Polygon{
            scaled(Domain::Vec2d{x0, y0}),
            scaled(Domain::Vec2d{x1, y0}),
            scaled(Domain::Vec2d{x1, y1}),
            scaled(Domain::Vec2d{x0, y1})
        };
    };
    return SequentialClearanceShape{
        .nozzle_polygons = {rectangle(-5., -5., 5., 5.)},
        .plate           = rectangle(0., 0., 250., 210.),
        .higher_slices   = {
            SequentialGantrySlice{
                  .height   = scaled(5.),
                  .box      = true,
                  .polygons = {rectangle(-300., -30., 300., -20.)}
            },
            SequentialGantrySlice{
                  .height   = scaled(15.),
                  .box      = false,
                  .polygons = {rectangle(-40., -40., 40., 40.)}
            }
        },
    };
}

} // namespace

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential gantry zones of an instance are those of the slices it reaches",
    "[SequentialClearance]"
)
{
    const SequentialClearanceShape shape = gantry_shape();
    // The boxes of the fixture are 10 mm tall: above the box slice, below the convex one.
    const std::vector<Domain::Polygons> zones = sequential_gantry_zones(*a, shape);
    REQUIRE(zones.size() == 2);
    CHECK_FALSE(zones[0].empty());
    CHECK(zones[1].empty());

    SECTION("A tall instance has both")
    {
        a->set_scaling_factor(Domain::Vec3d{1., 1., 2.});
        const std::vector<Domain::Polygons> tall = sequential_gantry_zones(*a, shape);
        CHECK_FALSE(tall[0].empty());
        CHECK_FALSE(tall[1].empty());
    }

    SECTION("A printer without higher slices has none")
    {
        CHECK(sequential_gantry_zones(*a, SequentialClearanceShape{.radius = 10.}).empty());
    }
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential gantry zones are computed again only when needed",
    "[SequentialClearance]"
)
{
    SequentialClearanceCache cache;
    const SequentialClearanceShape shape = gantry_shape();

    const SequentialClearanceCache::Zones first = cache.gantry_zones(*a, shape);
    REQUIRE(cache.computations() == 1);
    REQUIRE(cache.zones_size() == 1);
    REQUIRE_FALSE(first.empty());

    SECTION("Asking again, or for a moved instance, reuses the zones")
    {
        a->set_offset(a->get_offset() + Domain::Vec3d{30., -15., 0.});
        const SequentialClearanceCache::Zones moved = cache.gantry_zones(*a, shape);
        CHECK(cache.computations() == 1);
        CHECK(moved.revision == first.revision);
        CHECK(moved.slices == first.slices);
    }

    SECTION("The outline and the zones of an instance are kept apart")
    {
        const SequentialClearanceCache::Outline outline = cache.outline(*a, shape);
        CHECK(cache.computations() == 2);
        CHECK(outline.revision != first.revision);
        CHECK(cache.gantry_zones(*a, shape).revision == first.revision);
    }

    SECTION("A rotation computes them again")
    {
        a->set_rotation(Domain::Z, M_PI / 6.);
        const SequentialClearanceCache::Zones rotated = cache.gantry_zones(*a, shape);
        CHECK(cache.computations() == 2);
        CHECK(rotated.revision != first.revision);
        CHECK(rotated.slices != first.slices);
    }

    SECTION("A Z move computes them again")
    {
        // Sunk by 6 mm, the 10 mm box no longer reaches the box slice at 5 mm.
        a->set_offset(a->get_offset() + Domain::Vec3d{0., 0., -6.});
        const SequentialClearanceCache::Zones sunk = cache.gantry_zones(*a, shape);
        CHECK(cache.computations() == 2);
        CHECK(sunk.revision != first.revision);
        CHECK(sunk.empty());
    }

    SECTION("A changed part of the object computes them again")
    {
        Domain::ModelVolume* volume = a->get_object()->volumes.front();
        volume->set_scaling_factor(Domain::Vec3d{2., 1., 1.});
        const SequentialClearanceCache::Zones wider = cache.gantry_zones(*a, shape);
        CHECK(cache.computations() == 2);
        CHECK(wider.revision != first.revision);
        CHECK(wider.slices != first.slices);
    }

    SECTION("Copies of an object with a changed part compute them once")
    {
        Domain::ModelInstance* copy = a->get_object()->add_instance(*a);
        copy->set_offset(a->get_offset() + Domain::Vec3d{40., 0., 0.});
        cache.gantry_zones(*copy, shape);
        REQUIRE(cache.computations() == 1);

        a->get_object()->volumes.front()->set_scaling_factor(Domain::Vec3d{2., 1., 1.});
        const SequentialClearanceCache::Zones changed = cache.gantry_zones(*a, shape);
        CHECK(cache.computations() == 2);
        // The copy finds the zones of the first instance, computed for the same part.
        CHECK(cache.gantry_zones(*copy, shape).revision == changed.revision);
        CHECK(cache.computations() == 2);
    }

    SECTION("Another printer computes them again")
    {
        SequentialClearanceShape other = shape;
        other.higher_slices.pop_back();
        CHECK(cache.gantry_zones(*a, other).slices.size() == 1);
        CHECK(cache.computations() == 2);
    }

    SECTION("A lower instance has no zones")
    {
        a->set_scaling_factor(Domain::Vec3d{1., 1., 0.4});
        CHECK(cache.gantry_zones(*a, shape).empty());
        CHECK(cache.computations() == 2);
    }

    SECTION("Dropped zones are computed again")
    {
        cache.retain({b->id().id});
        CHECK(cache.zones_size() == 0);
        cache.gantry_zones(*a, shape);
        CHECK(cache.computations() == 2);
    }

    SECTION("Another instance placed in the same way shares the zones")
    {
        Domain::ModelInstance* copy = a->get_object()->add_instance(*a);
        copy->set_offset(a->get_offset() + Domain::Vec3d{40., 0., 0.});
        const SequentialClearanceCache::Zones shared = cache.gantry_zones(*copy, shape);
        CHECK(cache.computations() == 1);
        CHECK(cache.zones_size() == 2);
        CHECK(shared.revision == first.revision);
        CHECK(shared.slices == first.slices);

        // Rotated, it has zones of its own; the first instance keeps its zones.
        copy->set_rotation(Domain::Z, M_PI / 6.);
        CHECK(cache.gantry_zones(*copy, shape).revision != first.revision);
        CHECK(cache.computations() == 2);
        CHECK(cache.gantry_zones(*a, shape).revision == first.revision);
        CHECK(cache.computations() == 2);
    }

    SECTION("Another object of the same shape has zones of its own")
    {
        // B is a box equal to A, but another object: its mesh may change apart from A's.
        CHECK(cache.gantry_zones(*b, shape).slices == first.slices);
        CHECK(cache.computations() == 2);
    }
}

namespace {

Domain::Polygon scaled_rectangle(const double x0, const double y0, const double x1, const double y1)
{
    using Biz::Algorithms::Scaling::scaled;
    return Domain::Polygon{
        scaled(Domain::Vec2d{x0, y0}),
        scaled(Domain::Vec2d{x1, y0}),
        scaled(Domain::Vec2d{x1, y1}),
        scaled(Domain::Vec2d{x0, y1})
    };
}

double area_mm2(const Domain::ExPolygons& expolygons)
{
    double area = 0.;
    for (const Domain::ExPolygon& expolygon : expolygons) {
        area += expolygon.area();
    }
    using Biz::Algorithms::Scaling::SCALING_FACTOR;
    return area * SCALING_FACTOR * SCALING_FACTOR;
}

bool inside(const Domain::ExPolygons& expolygons, const Domain::Point& point)
{
    return Biz::Algorithms::ExPolygon::contains(expolygons, point, false);
}

} // namespace

TEST_CASE("Sequential gantry zones of a bed share one fill", "[SequentialClearance]")
{
    using Biz::Algorithms::Scaling::scaled;
    const Domain::Polygon plate = scaled_rectangle(0., 0., 250., 210.);
    // Two slices of an instance: the larger one holds the smaller one.
    const std::vector<Domain::Polygons> zones{
        {scaled_rectangle(-20., -20., 20., 20.)},
        {scaled_rectangle(-10., -10., 10., 10.)},
    };

    SECTION("Overlapping slices and instances are filled once")
    {
        const Domain::ExPolygons fill = sequential_gantry_zones_fill(
            {
                SequentialPlacedZones{&zones, Domain::Point{scaled(100.), scaled(100.)}},
                SequentialPlacedZones{&zones, Domain::Point{scaled(120.), scaled(100.)}},
            },
            plate
        );
        // 60 x 40: one area, without the overlap counted twice.
        CHECK(fill.size() == 1);
        CHECK(std::abs(area_mm2(fill) - 60. * 40.) < 0.01);
        CHECK(inside(fill, Domain::Point{scaled(110.), scaled(100.)}));
        CHECK_FALSE(inside(fill, Domain::Point{scaled(145.), scaled(100.)}));
    }

    SECTION("The fill is clipped by the plate, in the coordinates of the bed")
    {
        // An instance in the corner of the bed: a quarter of its zone is on the plate.
        const Domain::ExPolygons fill = sequential_gantry_zones_fill(
            {SequentialPlacedZones{&zones, Domain::Point{0, 0}}},
            plate
        );
        CHECK(std::abs(area_mm2(fill) - 20. * 20.) < 0.01);
        CHECK(inside(fill, Domain::Point{scaled(5.), scaled(5.)}));
        CHECK_FALSE(inside(fill, Domain::Point{scaled(-5.), scaled(5.)}));
    }

    SECTION("No instance, no fill")
    {
        CHECK(sequential_gantry_zones_fill({}, plate).empty());
    }
}

TEST_CASE("Sequential gantry zone edges are clipped by the plate", "[SequentialClearance]")
{
    using Biz::Algorithms::Scaling::scaled;
    const Domain::Polygon plate = scaled_rectangle(0., 0., 250., 210.);
    const std::vector<Domain::Polygons> zones{{scaled_rectangle(-20., -20., 20., 20.)}};
    const float half_width = float(scaled(0.5));

    // In the middle of the bed: the whole edge, 1 mm wide, relative to the instance.
    const Domain::ExPolygons whole = sequential_gantry_zone_edges(
        SequentialPlacedZones{&zones, Domain::Point{scaled(100.), scaled(100.)}},
        plate,
        half_width
    );
    CHECK(std::abs(area_mm2(whole) - (41. * 41. - 39. * 39.)) < 0.5);
    CHECK(inside(whole, Domain::Point{scaled(20.), 0}));
    CHECK_FALSE(inside(whole, Domain::Point{0, 0}));

    // At the left edge of the bed: the left side of the zone is off the plate.
    const Domain::ExPolygons clipped = sequential_gantry_zone_edges(
        SequentialPlacedZones{&zones, Domain::Point{scaled(10.), scaled(100.)}},
        plate,
        half_width
    );
    CHECK(inside(clipped, Domain::Point{scaled(20.), 0}));
    CHECK_FALSE(inside(clipped, Domain::Point{scaled(-20.), 0}));
    CHECK(area_mm2(clipped) < area_mm2(whole));
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential gantry zones are placed relative to the bed of the instance",
    "[SequentialClearance]"
)
{
    using Biz::Algorithms::Scaling::scaled;
    Domain::BedInstance& second_bed = config_container->add_bed_instance();
    second_bed.transformation.set_offset(Domain::Vec3d{300., 0., 0.});
    a->set_offset(Domain::Vec3d{310., 20., a->get_offset().z()});
    CHECK(sequential_offset_on_bed(second_bed, *a) == Domain::Point{scaled(10.), scaled(20.)});
    CHECK(sequential_offset_on_bed(first_bed(), *a) == Domain::Point{scaled(310.), scaled(20.)});
}

TEST_CASE_METHOD(
    SequentialProjectFixture,
    "Sequential clearance outlines are computed again only when needed",
    "[SequentialClearance]"
)
{
    SequentialClearanceCache cache;
    const SequentialClearanceShape shape{.radius = 10.};

    const SequentialClearanceCache::Outline first = cache.outline(*a, shape);
    REQUIRE(cache.computations() == 1);
    REQUIRE(!first.polygons.empty());

    SECTION("Asking again, or for a moved instance, reuses the outline")
    {
        cache.outline(*a, shape);
        a->set_offset(a->get_offset() + Domain::Vec3d{30., -15., 0.});
        const SequentialClearanceCache::Outline moved = cache.outline(*a, shape);
        CHECK(cache.computations() == 1);
        CHECK(moved.revision == first.revision);
        CHECK(moved.polygons == first.polygons);
    }

    SECTION("A rotation computes it again")
    {
        a->set_rotation(Domain::Z, M_PI / 6.);
        const SequentialClearanceCache::Outline rotated = cache.outline(*a, shape);
        CHECK(cache.computations() == 2);
        CHECK(rotated.revision != first.revision);
        CHECK(rotated.polygons != first.polygons);
    }

    SECTION("Sinking the instance computes it again")
    {
        a->set_offset(a->get_offset() + Domain::Vec3d{0., 0., -5.});
        cache.outline(*a, shape);
        CHECK(cache.computations() == 2);
    }

    SECTION("Another clearance computes it again")
    {
        cache.outline(*a, SequentialClearanceShape{.radius = 20.});
        CHECK(cache.computations() == 2);
    }

    SECTION("A changed part of the object computes it again")
    {
        Domain::ModelVolume* volume = a->get_object()->volumes.front();
        volume->set_scaling_factor(Domain::Vec3d{2., 1., 1.});
        cache.outline(*a, shape);
        CHECK(cache.computations() == 2);
    }

    SECTION("Each instance has its own outline")
    {
        cache.outline(*b, shape);
        CHECK(cache.computations() == 2);
        cache.outline(*a, shape);
        CHECK(cache.computations() == 2);
    }

    SECTION("Dropped outlines are computed again")
    {
        cache.retain({b->id().id});
        cache.outline(*a, shape);
        CHECK(cache.computations() == 2);
    }
}

namespace {

/**
 * @brief The fixture project on a custom printer without a gantry model: the check uses its
 * generic model, with a box over the whole bed at extruder_clearance_height.
 */
struct GenericPrinterFixture : SequentialProjectFixture
{
    void set_clearance(const double height, const double radius)
    {
        set_printer(std::string{}, height, radius);
    }

    void set_printer(const std::string& printer_model, const double height, const double radius)
    {
        Domain::Preset::SelectedPreset& preset{config_container->mutable_selected_preset()};
        Domain::ConfigPack config{preset.config()};
        auto& items = std::get<Domain::ConfigPackFDM>(config).printer.items;
        items.opt("printer_model").set(printer_model);
        items.opt("printer_notes").set(std::string{});
        items.opt("extruder_clearance_height").set(height);
        items.opt("extruder_clearance_radius").set(radius);
        preset = Domain::Preset::SelectedPreset::make(preset.metadata(), config);
    }

    SequentialClearanceShape shape() const
    {
        const Domain::ConfigPack config = config_container->build_print_config();
        return sequential_clearance_shape(std::get<Domain::ConfigPackFDM>(config));
    }

    /**
     * @brief The Y extent of the hull of @p instance on its bed, in millimetres.
     */
    std::pair<double, double> hull_y(const Domain::ModelInstance& instance)
    {
        using Biz::Algorithms::Scaling::unscaled;
        const Domain::Point offset = sequential_offset_on_bed(first_bed(), instance);
        double min_y               = std::numeric_limits<double>::max();
        double max_y               = std::numeric_limits<double>::lowest();
        for (const Domain::Point& point : sequential_clearance_hull(instance).points) {
            min_y = std::min(min_y, unscaled(point.y() + offset.y()));
            max_y = std::max(max_y, unscaled(point.y() + offset.y()));
        }
        return {min_y, max_y};
    }

    /**
     * @brief Makes the 10 mm box @p instance @p height tall, standing on the bed, with the middle
     * of its hull at @p middle_y on the bed.
     */
    void make_tall(Domain::ModelInstance& instance, const double height, const double middle_y)
    {
        instance.set_scaling_factor(Domain::Vec3d{1., 1., height / 10.});
        Biz::Algorithms::ModelObject::ensure_on_bed(*instance.get_object());
        const auto [min_y, max_y] = hull_y(instance);
        instance.set_offset(
            instance.get_offset() + Domain::Vec3d{0., middle_y - 0.5 * (min_y + max_y), 0.}
        );
    }

    /**
     * @brief The fill of the gantry zones of the first bed while @p moving is moved.
     */
    Domain::ExPolygons fill(
        SequentialClearanceCache& cache,
        const SequentialClearanceShape& shape,
        const Domain::ModelInstance* moving
    )
    {
        const std::vector<SequentialClearanceBed> beds =
            sequential_clearance_beds(*project, {ref(moving)});
        REQUIRE(beds.size() == 1);
        std::vector<SequentialPlacedZones> placed;
        for (const Domain::ModelInstance* owner : sequential_gantry_zone_owners(beds.front())) {
            const SequentialClearanceCache::Zones& zones = cache.gantry_zones(*owner, shape);
            if (!zones.empty()) {
                placed.push_back(
                    SequentialPlacedZones{
                        &zones.slices,
                        sequential_offset_on_bed(*beds.front().bed, *owner)
                    }
                );
            }
        }
        return sequential_gantry_zones_fill(placed, shape.plate);
    }

    /**
     * @brief The X extent of the plate of @p shape, in millimetres.
     */
    static std::pair<double, double> plate_x(const SequentialClearanceShape& shape)
    {
        using Biz::Algorithms::Scaling::unscaled;
        double min_x = std::numeric_limits<double>::max();
        double max_x = std::numeric_limits<double>::lowest();
        for (const Domain::Point& point : shape.plate.points) {
            min_x = std::min(min_x, unscaled(point.x()));
            max_x = std::max(max_x, unscaled(point.x()));
        }
        return {min_x, max_x};
    }
};

} // namespace

TEST_CASE_METHOD(
    GenericPrinterFixture,
    "Sequential gantry zone of a printer without a gantry model is its box at the clearance height",
    "[SequentialClearance]"
)
{
    using Biz::Algorithms::Scaling::scaled;
    set_clearance(15., 20.);
    const SequentialClearanceShape generic = shape();
    REQUIRE(generic.nozzle_boxes.size() == 1);
    REQUIRE(generic.higher_slices.size() == 1);
    CHECK(generic.higher_slices.front().height == scaled(15.));
    CHECK(generic.radius == 20.);

    // The boxes of the fixture are 10 mm tall, lower than the box: no zone.
    SequentialClearanceCache cache;
    CHECK(cache.gantry_zones(*a, generic).empty());
    CHECK(cache.gantry_zones(*b, generic).empty());

    // A made exactly 20 mm tall, standing on the bed, its hull in the middle at Y 60 mm.
    make_tall(*a, 20., 60.);
    const Domain::BoundingBox3d box =
        Biz::Algorithms::ModelObject::instance_bounding_box(*a->get_object(), *a);
    CHECK(std::abs(box.min.z()) < 1e-6);
    CHECK(std::abs(box.max.z() - 20.) < 1e-6);
    // As the check sees it: the hull reaches 20 mm, not more.
    CHECK_FALSE(sequential_clearance_hull(*a, scaled(20.)).points.empty());
    CHECK(sequential_clearance_hull(*a, scaled(20.01)).points.empty());

    const auto [plate_min_x, plate_max_x] = plate_x(generic);
    const auto [a_min_y, a_max_y]         = hull_y(*a);
    const double width                    = plate_max_x - plate_min_x;
    const double middle_a                 = 0.5 * (a_min_y + a_max_y);
    const double depth_a                  = a_max_y - a_min_y + 2. * generic.radius;
    REQUIRE(a_min_y - generic.radius > 0.);
    const auto band_point = [&](const double x, const double y)
    { return Domain::Point{scaled(x), scaled(y)}; };

    SECTION("While C moves, A and B are printed before it, and only A has a zone")
    {
        // The fill is a band across the whole plate: the depth of A widened by the clearance
        // radius on both sides, as the check sweeps the box.
        const Domain::ExPolygons zones_fill = fill(cache, generic, c);
        REQUIRE(zones_fill.size() == 1);
        INFO(
            "plate X "
            << plate_min_x
            << ".."
            << plate_max_x
            << ", A Y "
            << a_min_y
            << ".."
            << a_max_y
        );
        CHECK(std::abs(area_mm2(zones_fill) - width * depth_a) < 0.01 * width * depth_a);
        CHECK(inside(zones_fill, band_point(plate_min_x + 1., middle_a)));
        CHECK(inside(zones_fill, band_point(plate_max_x - 1., middle_a)));
        CHECK_FALSE(
            inside(zones_fill, band_point(plate_min_x + 1., a_max_y + generic.radius + 2.))
        );
        CHECK_FALSE(
            inside(zones_fill, band_point(plate_min_x + 1., a_min_y - generic.radius - 2.))
        );
    }

    SECTION(
        "Several tall objects printed before the moving one: the fill is the union of their bands"
    )
    {
        make_tall(*b, 30., 160.);
        const auto [b_min_y, b_max_y] = hull_y(*b);
        const double depth_b          = b_max_y - b_min_y + 2. * generic.radius;
        // The bands lie apart, within the plate.
        REQUIRE(a_max_y + generic.radius < b_min_y - generic.radius - 10.);
        const Domain::ExPolygons zones_fill = fill(cache, generic, c);
        CHECK(zones_fill.size() == 2);
        CHECK(
            std::abs(area_mm2(zones_fill) - width * (depth_a + depth_b))
            < 0.01 * width * (depth_a + depth_b)
        );
        CHECK(inside(zones_fill, band_point(plate_min_x + 1., middle_a)));
        CHECK(inside(zones_fill, band_point(plate_max_x - 1., 0.5 * (b_min_y + b_max_y))));
        // Between the bands.
        CHECK_FALSE(inside(zones_fill, band_point(plate_min_x + 1., 0.5 * (a_max_y + b_min_y))));

        // The bands overlap when B comes closer: one area, not counted twice.
        make_tall(*b, 30., middle_a + 20.);
        const Domain::ExPolygons joined = fill(cache, generic, c);
        CHECK(joined.size() == 1);
        CHECK(
            std::abs(area_mm2(joined) - width * (depth_a + 20.)) < 0.01 * width * (depth_a + 20.)
        );
    }

    SECTION("A change of extruder_clearance_height computes the zones again")
    {
        const SequentialClearanceCache::Zones first = cache.gantry_zones(*a, generic);
        REQUIRE_FALSE(first.empty());

        // At exactly the height of A: A still reaches the box.
        set_clearance(20., 20.);
        const SequentialClearanceShape at_top = shape();
        REQUIRE(at_top.higher_slices.size() == 1);
        CHECK(at_top.higher_slices.front().height == scaled(20.));
        const SequentialClearanceCache::Zones& top_zones = cache.gantry_zones(*a, at_top);
        CHECK(top_zones.revision != first.revision);
        CHECK_FALSE(top_zones.empty());

        // Above A: no zone any more.
        set_clearance(25., 20.);
        const SequentialClearanceCache::Zones& above = cache.gantry_zones(*a, shape());
        CHECK(above.revision != first.revision);
        CHECK(above.empty());
        CHECK(fill(cache, shape(), c).empty());
    }

    SECTION("A change of extruder_clearance_radius computes the zones again")
    {
        const SequentialClearanceCache::Zones first = cache.gantry_zones(*a, generic);
        set_clearance(15., 30.);
        const SequentialClearanceShape wider = shape();
        CHECK(cache.gantry_zones(*a, wider).revision != first.revision);
        // The band is 20 mm deeper.
        const Domain::ExPolygons zones_fill = fill(cache, wider, c);
        REQUIRE(zones_fill.size() == 1);
        const double depth = a_max_y - a_min_y + 2. * 30.;
        CHECK(std::abs(area_mm2(zones_fill) - width * depth) < 0.01 * width * depth);
    }
}

namespace {

/**
 * @brief The extents of the hull of @p instance relative to its offset (see
 * sequential_clearance_hull()), in which its outline is.
 */
Domain::BoundingBox2crd hull_extents(const Domain::ModelInstance& instance)
{
    return Biz::Algorithms::Polygon::get_extents(sequential_clearance_hull(instance));
}

double area_mm2(const Domain::Polygons& polygons)
{
    double area = 0.;
    for (const Domain::Polygon& polygon : polygons) {
        area += Biz::Algorithms::Polygon::area(polygon);
    }
    using Biz::Algorithms::Scaling::SCALING_FACTOR;
    return area * SCALING_FACTOR * SCALING_FACTOR;
}

/**
 * @brief Sets the resources directory, which holds the gantry models, to that of the source tree
 * while it exists.
 */
struct SourceResourcesScope
{
    SourceResourcesScope()
    {
        set_resources_dir(TEST_RESOURCES_DIR);
    }

    ~SourceResourcesScope()
    {
        set_resources_dir(previous);
    }

    std::string previous{resources_dir()};
};

/**
 * @brief The point @p corner of a bounding box moved by @p dx and @p dy millimetres.
 */
Domain::Point moved(const Domain::Point& corner, const double dx, const double dy)
{
    using Biz::Algorithms::Scaling::scaled;
    return corner + Domain::Point{scaled(dx), scaled(dy)};
}

} // namespace

TEST_CASE_METHOD(
    GenericPrinterFixture,
    "Sequential clearance outline of a printer without a gantry model is the zone of the check",
    "[SequentialClearance]"
)
{
    using Biz::Algorithms::Polygon::contains;
    set_clearance(15., 20.);
    const SequentialClearanceShape generic = shape();
    REQUIRE(generic.nozzle_boxes.size() == 1);
    SequentialClearanceCache cache;
    // The round outline of the clearance radius that the plater drew before.
    const Domain::Polygons round =
        cache.outline(*a, SequentialClearanceShape{.radius = 20.}).polygons;

    // C moves: A is printed before it, its zone is where C may not be, the bounding box of the
    // hull (a 20 mm square, 10 mm tall) widened by 20 mm, with sharp corners.
    const std::vector<SequentialClearanceBed> beds = sequential_clearance_beds(*project, {ref(c)});
    REQUIRE(beds.size() == 1);
    REQUIRE(beds.front().others.size() == 2);
    const SequentialClearanceOther& other_a = beds.front().others.front();
    REQUIRE(other_a.instance == a);
    REQUIRE(other_a.printed_before);
    REQUIRE_FALSE(other_a.printed_after);
    const Domain::Polygons outline =
        cache.outline(*a, sequential_clearance_shape_around(generic, other_a)).polygons;
    const Domain::BoundingBox2crd hull = hull_extents(*a);
    CHECK(std::abs(area_mm2(outline) - 60. * 60.) < 36.);
    // The corners: inside, where the round outline is not.
    for (const Domain::Point& corner : {moved(hull.max, 19.5, 19.5), moved(hull.min, -19.5, -19.5)})
    {
        CHECK(contains(outline, corner));
        CHECK_FALSE(contains(round, corner));
    }
    CHECK_FALSE(contains(outline, moved(hull.max, 20.5, 20.5)));

    SECTION("A moves: C is printed after it, its zone is the same for a box")
    {
        const std::vector<SequentialClearanceBed> moving_a =
            sequential_clearance_beds(*project, {ref(a)});
        REQUIRE(moving_a.size() == 1);
        const SequentialClearanceOther& other_c = moving_a.front().others.back();
        REQUIRE(other_c.instance == c);
        REQUIRE_FALSE(other_c.printed_before);
        const Domain::Polygons outline_c =
            cache.outline(*c, sequential_clearance_shape_around(generic, other_c)).polygons;
        CHECK(std::abs(area_mm2(outline_c) - 60. * 60.) < 36.);
        CHECK(contains(outline_c, moved(hull_extents(*c).max, 19.5, 19.5)));
    }

    SECTION("A change of extruder_clearance_radius computes the outline again")
    {
        set_clearance(15., 30.);
        const Domain::Polygons wider =
            cache.outline(*a, sequential_clearance_shape_around(shape(), other_a)).polygons;
        CHECK(std::abs(area_mm2(wider) - 80. * 80.) < 64.);
    }
}

TEST_CASE_METHOD(
    GenericPrinterFixture,
    "Sequential clearance outline of a printer with a gantry model is unchanged",
    "[SequentialClearance]"
)
{
    const SourceResourcesScope resources;
    for (const std::string printer_model : {"COREONE", "MK4"}) {
        INFO(printer_model);
        set_printer(printer_model, 15., 20.);
        const SequentialClearanceShape gantry = shape();
        CHECK_FALSE(gantry.nozzle_polygons.empty());
        CHECK(gantry.nozzle_boxes.empty());
        // B moves: the outlines around A and C are the zones of the nozzle slice of the hulls.
        SequentialClearanceCache cache;
        const std::vector<SequentialClearanceBed> beds =
            sequential_clearance_beds(*project, {ref(b)});
        REQUIRE(beds.size() == 1);
        REQUIRE(beds.front().others.size() == 2);
        for (const SequentialClearanceOther& other : beds.front().others) {
            const SequentialClearanceShape around =
                sequential_clearance_shape_around(gantry, other);
            const Domain::Polygons outline = cache.outline(*other.instance, around).polygons;
            CHECK_FALSE(outline.empty());
            CHECK(
                outline
                == sequential_clearance_outline(sequential_clearance_hull(*other.instance), around)
            );
        }
    }
}
