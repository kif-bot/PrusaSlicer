#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>
#include <utility>
#include <vector>

#include "Slic3r/App/Plater/SequentialClearance.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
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
using App::Plater::sequential_print_numbers;
using App::Plater::SequentialClearanceBed;
using App::Plater::SequentialClearanceCache;
using App::Plater::SequentialClearanceOther;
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
