#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ArrangeGizmo.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/ArrangeInteractor.hpp"
#include "Slic3r/Biz/IArrangeEventsListener.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IPresetChangedListener.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "libslic3r/SequentialArrange.hpp"
#include <algorithm>
#include <limits>
#include <memory>
#include <chrono>
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <thread>

using namespace Slic3r;

struct ArrangeEventsListener : Biz::IArrangeEventsListener
{
    void on_elements_not_arranged(Domain::SelectionId project, const Domain::ElementRefs& elements)
        override
    {
        (void)project;
        not_arranged = elements;
    }

    Domain::ElementRefs not_arranged;
};

struct ArrangeInteractorFixture
{
    ArrangeInteractorFixture()
    {
        Biz::Platform::PlatformServices::instance().set_job_manager(
            std::make_unique<Biz::Platform::JobManager::JobManager>(dispatcher));

        set_data_dir(Tests::get_datadir().string());

        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir()));

        project_id = project_interactor.new_project();
        arrange_interactor.add_listener<Biz::IArrangeEventsListener>(&arrange_listener);

        project = &workbench.project(project_id);
        config_container = &project_interactor.selected_config_container();

        const auto& bed{*project->bed_container().beds().front()};
        const Domain::Vec2d bed_size{bed.contour_aabb_extent()};
        cube_size = std::min(bed_size.x(), bed_size.y()) * 0.7;

        initial_instance = add_cube(0.25);
        REQUIRE(initial_instance);
    }

    ~ArrangeInteractorFixture()
    {
        dispatcher.close();
    }

    const Domain::ModelInstance* add_cube(double relative_size = 1.0)
    {
        const double side{cube_size * relative_size};
        const Domain::ElementRefs refs{scene_interactor.new_object_from_mesh(
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::make_cube(side, side, side)})};

        REQUIRE(refs.size() == 1);
        const Domain::ElementRef& ref{refs.front()};
        const Domain::ModelInstance* instance{
            project->find_instance_by_id(ref.object_id, ref.instance_id)};
        REQUIRE(instance);
        return instance;
    }

    Domain::ElementRef instance_ref(const Domain::ModelInstance* instance) const
    {
        return Domain::ElementRef{instance->get_object()->id().id, instance->id().id};
    }

    std::vector<const Domain::ModelInstance*> add_overlapping_instances(
        const Domain::ModelInstance* source,
        std::size_t count)
    {
        std::vector<const Domain::ModelInstance*> created;
        created.reserve(count);

        scene_interactor.set_object_selection(
            {Biz::Scene::SelectionMode::Instance, {instance_ref(source)}});

        for (std::size_t index{}; index < count; ++index) {
            const Domain::ElementRefs refs{scene_interactor.add_instance(Domain::Vec2d{0.0, 0.0})};
            REQUIRE(refs.size() == 1);

            const Domain::ElementRef& ref{refs.front()};
            const Domain::ModelInstance* instance{
                project->find_instance_by_id(ref.object_id, ref.instance_id)};
            REQUIRE(instance);
            created.push_back(instance);
        }

        return created;
    }

    void run_arrange(
        const std::vector<Biz::BedToArrange>& beds,
        std::optional<std::size_t> config_container_to_add_beds,
        const Domain::ConstModelInstanceList& extra)
    {
        using namespace std::chrono_literals;

        bool finished{false};
        arrange_interactor.arrange(
            project_id,
            beds,
            config_container_to_add_beds,
            extra,
            Biz::Arrange::Settings{},
            [&finished]() { finished = true; });

        const auto wait_start{std::chrono::steady_clock::now()};
        while (!finished && (std::chrono::steady_clock::now() - wait_start) < 5s) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(1ms);
        }

        REQUIRE(finished);
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Biz::Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    ArrangeEventsListener arrange_listener;
    Biz::ArrangeInteractor arrange_interactor{scene_interactor, workbench};
    Domain::SelectionId project_id{0};
    Domain::Project* project{nullptr};
    Domain::ConfigContainer* config_container{nullptr};
    const Domain::ModelInstance* initial_instance{nullptr};
    double cube_size{0.0};
};

TEST_CASE_METHOD(
    ArrangeInteractorFixture,
    "Arranges all instances in config container and adds beds when needed",
    "[ArrangeInteractor]")
{
    add_cube();
    add_cube();

    const std::size_t beds_before{config_container->bed_instances().size()};
    const Domain::SelectionId config_container_id{config_container->id().id};

    std::vector<Biz::BedToArrange> beds;
    Domain::ConstModelInstanceList instances;
    for (const auto& bed_instance : config_container->bed_instances()) {
        beds.push_back(
            {Domain::BedRef{config_container_id, bed_instance->id().id}, bed_instance->index()});
        instances.insert(
            instances.end(),
            bed_instance->model_instances.begin(),
            bed_instance->model_instances.end());
    }
    const Domain::ModelInstanceList& unplaced{
        scene_interactor.unplaced_model_instances(project_id)};
    instances.insert(instances.end(), unplaced.begin(), unplaced.end());

    run_arrange(beds, config_container_id, instances);

    CHECK(config_container->bed_instances().size() > beds_before);
    CHECK(project->unplaced_model_instances().empty());
    CHECK(arrange_listener.not_arranged.empty());
}

TEST_CASE_METHOD(
    ArrangeInteractorFixture,
    "Arranges selected instances in config container while keeping non selected fixed",
    "[ArrangeInteractor]")
{
    const Domain::ModelInstance* selected_a{add_cube()};
    const Domain::ModelInstance* selected_b{add_cube()};
    const Domain::ModelInstance* selected_c{add_cube()};

    const std::size_t beds_before{config_container->bed_instances().size()};
    const Domain::SelectionId config_container_id{config_container->id().id};

    const Domain::Vec3d fixed_offset_before{initial_instance->get_offset()};

    const Domain::ElementRefs
        selection{instance_ref(selected_a), instance_ref(selected_b), instance_ref(selected_c)};
    scene_interactor.set_object_selection({Biz::Scene::SelectionMode::Instance, selection});

    auto is_selected = [&selection](const Domain::ElementRef& ref)
    { return std::find(selection.begin(), selection.end(), ref) != selection.end(); };
    std::vector<Biz::BedToArrange> beds;
    for (const auto& bed_instance : config_container->bed_instances()) {
        Biz::BedToArrange bed{{config_container_id, bed_instance->id().id}, bed_instance->index()};
        bed.fixed_wipe_tower = true;
        for (const Domain::ModelInstance* instance : bed_instance->model_instances) {
            if (!is_selected(instance_ref(instance))) {
                bed.fixed.push_back(instance);
            }
        }
        beds.push_back(std::move(bed));
    }

    Domain::ConstModelInstanceList selected_instances;
    for (const Domain::ElementRef& ref : selection) {
        const Domain::ModelInstance* instance{
            project->find_instance_by_id(ref.object_id, ref.instance_id)};
        REQUIRE(instance);
        selected_instances.push_back(instance);
    }

    run_arrange(beds, config_container_id, selected_instances);

    CHECK(initial_instance->get_offset().isApprox(fixed_offset_before));
    CHECK(config_container->bed_instances().size() > beds_before);

    std::set<std::size_t> selected_ids;
    for (const Domain::ElementRef& ref : selection) {
        selected_ids.insert(ref.instance_id);
    }
    for (const Domain::ModelInstance* unplaced_instance : project->unplaced_model_instances()) {
        CHECK(!selected_ids.contains(unplaced_instance->id().id));
    }
}

TEST_CASE_METHOD(
    ArrangeInteractorFixture,
    "Arranges full selected bed without adding beds and reports not arranged instances",
    "[ArrangeInteractor]")
{
    const Domain::ModelInstance* base_instance{add_cube()};
    add_overlapping_instances(base_instance, 3);

    const std::size_t beds_before{config_container->bed_instances().size()};
    REQUIRE(!scene_interactor.bed_selection().selected_beds().empty());
    const Domain::BedRef bed_ref{scene_interactor.bed_selection().selected_beds().front()};

    scene_interactor.bed_selection().select_one(bed_ref);

    const Domain::BedInstance* bed_instance{project->find_bed_instance_by_id(bed_ref.instance_id)};
    REQUIRE(bed_instance);

    Biz::BedToArrange bed_to_arrange;
    bed_to_arrange.ref   = bed_ref;
    bed_to_arrange.index = bed_instance->index();
    bed_to_arrange.arrangeable.insert(
        bed_to_arrange.arrangeable.end(),
        bed_instance->model_instances.begin(),
        bed_instance->model_instances.end());

    REQUIRE(bed_to_arrange.arrangeable.size() >= 2);

    run_arrange({bed_to_arrange}, std::nullopt, {});

    CHECK(config_container->bed_instances().size() == beds_before);
    CHECK(!arrange_listener.not_arranged.empty());
    CHECK(arrange_listener.not_arranged.size() < bed_to_arrange.arrangeable.size());
}

TEST_CASE_METHOD(
    ArrangeInteractorFixture,
    "Arranges selected instances on selected bed and keeps non selected fixed",
    "[ArrangeInteractor]")
{
    const Domain::ModelInstance* selected_a{add_cube(0.35)};
    const auto selected_clones{add_overlapping_instances(selected_a, 1)};
    REQUIRE(selected_clones.size() == 1);
    const Domain::ModelInstance* selected_b{selected_clones.front()};

    const std::size_t beds_before{config_container->bed_instances().size()};
    REQUIRE(!scene_interactor.bed_selection().selected_beds().empty());
    const Domain::BedRef bed_ref{scene_interactor.bed_selection().selected_beds().front()};
    scene_interactor.bed_selection().select_one(bed_ref);

    const Domain::Vec3d fixed_offset_before{initial_instance->get_offset()};

    const Domain::ElementRefs selection{instance_ref(selected_a), instance_ref(selected_b)};
    scene_interactor.set_object_selection({Biz::Scene::SelectionMode::Instance, selection});

    const Domain::Vec3d selected_a_offset_before{selected_a->get_offset()};
    const Domain::Vec3d selected_b_offset_before{selected_b->get_offset()};
    REQUIRE(selected_a_offset_before.isApprox(selected_b_offset_before));

    const Domain::BedRefs selected_beds{scene_interactor.bed_selection().selected_beds()};
    std::set<const Domain::ModelInstance*> selected_on_bed;
    auto is_selected = [&selection](const Domain::ElementRef& ref)
    { return std::find(selection.begin(), selection.end(), ref) != selection.end(); };
    std::vector<Biz::BedToArrange> beds;

    for (const Domain::BedRef& selected_bed : selected_beds) {
        Biz::BedToArrange bed;
        bed.ref              = selected_bed;
        bed.fixed_wipe_tower = false;

        const Domain::BedInstance* bed_instance{
            project->find_bed_instance_by_id(selected_bed.instance_id)};
        REQUIRE(bed_instance);
        bed.index = bed_instance->index();

        for (const Domain::ModelInstance* instance : bed_instance->model_instances) {
            if (is_selected(instance_ref(instance))) {
                bed.arrangeable.push_back(instance);
                selected_on_bed.insert(instance);
            } else {
                bed.fixed.push_back(instance);
            }
        }

        beds.push_back(std::move(bed));
    }

    Domain::ConstModelInstanceList extra;
    for (const Domain::ElementRef& ref : selection) {
        const Domain::ModelInstance* instance{
            project->find_instance_by_id(ref.object_id, ref.instance_id)};
        REQUIRE(instance);
        if (!selected_on_bed.contains(instance)) {
            extra.push_back(instance);
        }
    }

    run_arrange(beds, std::nullopt, extra);

    CHECK(config_container->bed_instances().size() == beds_before);
    CHECK(initial_instance->get_offset().isApprox(fixed_offset_before));

    for (const Domain::ElementRef& ref : arrange_listener.not_arranged) {
        CHECK(std::find(selection.begin(), selection.end(), ref) != selection.end());
    }

    const std::size_t selected_not_arranged_count{arrange_listener.not_arranged.size()};
    CHECK(selected_not_arranged_count <= selection.size());
    CHECK(selected_not_arranged_count < selection.size());

    const bool at_least_one_selected_moved{
        !selected_a->get_offset().isApprox(selected_a_offset_before)
        || !selected_b->get_offset().isApprox(selected_b_offset_before)};
    CHECK((selected_not_arranged_count > 0 || at_least_one_selected_moved));
}

namespace {

struct SequentialArrangeEventsListener : Biz::IArrangeEventsListener
{
    void
    on_sequential_arrange_failed(Domain::SelectionId, Biz::SequentialArrangeError error) override
    {
        errors.push_back(error);
    }

    void on_sequential_arrange_object_out_of_range(
        Domain::SelectionId,
        const std::string& object_name
    ) override
    {
        out_of_range_objects.push_back(object_name);
    }

    void on_sequential_arrange_kept_other_printers(Domain::SelectionId) override
    {
        ++kept_other_printers;
    }

    std::vector<Biz::SequentialArrangeError> errors;
    std::vector<std::string> out_of_range_objects;
    int kept_other_printers{0};
};

/**
 * @brief A printer with complete_objects. The extruder model of the Core One has a box over the
 * whole bed above 170 mm, so an object taller than that must be printed last.
 */
struct SequentialArrangeFixture : ArrangeInteractorFixture
{
    SequentialArrangeFixture()
    {
        set_resources_dir(TEST_RESOURCES_DIR);
        arrange_interactor.add_listener<Biz::IArrangeEventsListener>(&sequential_listener);
        set_complete_objects(true);
    }

    ~SequentialArrangeFixture()
    {
        set_resources_dir(previous_resources_dir);
    }

    void set_complete_objects(const bool enable)
    {
        set_complete_objects(*config_container, enable);
    }

    static void set_complete_objects(Domain::ConfigContainer& container, const bool enable)
    {
        Domain::Preset::SelectedPreset& preset{container.mutable_selected_preset()};
        Domain::ConfigPack config{preset.config()};
        auto& fdm{std::get<Domain::ConfigPackFDM>(config)};
        fdm.print.items.opt("complete_objects").set(enable);
        fdm.printer.items.opt("printer_model").set(std::string{"COREONE"});
        preset = Domain::Preset::SelectedPreset::make(preset.metadata(), config);
    }

    const Domain::ModelInstance* add_box(const double size, const double height)
    {
        const Domain::ElementRefs refs{scene_interactor.new_object_from_mesh(
            Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::make_cube(size, size, height)}
        )};
        REQUIRE(refs.size() == 1);
        const Domain::ModelInstance* instance{
            project->find_instance_by_id(refs.front().object_id, refs.front().instance_id)
        };
        REQUIRE(instance);
        return instance;
    }

    // "Arrange all" as the arrange dialog and the CLI request it.
    void arrange_all()
    {
        std::vector<Biz::BedToArrange> beds;
        Domain::ConstModelInstanceList instances;
        for (const auto& bed_instance : config_container->bed_instances()) {
            beds.push_back(
                {Domain::BedRef{config_container->id().id, bed_instance->id().id},
                 bed_instance->index()}
            );
            instances.insert(
                instances.end(),
                bed_instance->model_instances.begin(),
                bed_instance->model_instances.end()
            );
        }
        const Domain::ModelInstanceList& unplaced{
            scene_interactor.unplaced_model_instances(project_id)
        };
        instances.insert(instances.end(), unplaced.begin(), unplaced.end());
        run_arrange_beds(beds, config_container->id().id, instances);
    }

    // "Arrange selected beds" with one bed.
    void arrange_bed(const Domain::BedInstance& bed_instance)
    {
        Biz::BedToArrange
            bed{{config_container->id().id, bed_instance.id().id}, bed_instance.index()};
        bed.arrangeable.insert(
            bed.arrangeable.end(),
            bed_instance.model_instances.begin(),
            bed_instance.model_instances.end()
        );
        run_arrange_beds({bed}, std::nullopt, {});
    }

    void run_arrange_beds(
        const std::vector<Biz::BedToArrange>& beds,
        std::optional<std::size_t> config_container_to_add_beds,
        const Domain::ConstModelInstanceList& extra
    )
    {
        using namespace std::chrono_literals;

        start_arrange_beds(beds, config_container_to_add_beds, extra);
        wait_for_arrange();
    }

    void start_arrange_beds(
        const std::vector<Biz::BedToArrange>& beds,
        std::optional<std::size_t> config_container_to_add_beds,
        const Domain::ConstModelInstanceList& extra
    )
    {
        finished = 0;
        checked.reset();
        if (check_only) {
            arrange_interactor.check_sequential_arrange(
                project_id,
                beds,
                config_container_to_add_beds,
                extra,
                Biz::Arrange::Settings{},
                [this](const std::optional<Biz::CheckedSequentialArrange>& result)
                {
                    ++finished;
                    applied = result.has_value();
                    checked = result;
                }
            );
        } else {
            arrange_interactor.arrange_beds(
                project_id,
                beds,
                config_container_to_add_beds,
                extra,
                Biz::Arrange::Settings{},
                [this](const bool was_applied)
                {
                    ++finished;
                    applied = was_applied;
                }
            );
        }
    }

    void wait_for_arrange()
    {
        using namespace std::chrono_literals;

        const auto wait_start{std::chrono::steady_clock::now()};
        while (finished == 0 && (std::chrono::steady_clock::now() - wait_start) < 120s) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(1ms);
        }
        REQUIRE(finished == 1);
    }

    // Moves @p instance to @p position relative to @p bed_instance.
    void move_to_bed(
        const Domain::ModelInstance* instance,
        const Domain::BedInstance& bed_instance,
        const Domain::Vec2d& position
    )
    {
        const Domain::Vec2d bed_offset{
            Domain::Transformation{bed_instance.transformation}.get_offset().head<2>()
        };
        scene_interactor.transform_instances({{instance_ref(instance), bed_offset + position, 0.}});
    }

    Domain::Vec2d offset_on_bed(const Domain::ModelInstance* instance) const
    {
        const Domain::BedInstance* bed{bed_of(instance)};
        REQUIRE(bed);
        return instance->get_offset().head<2>()
            - Domain::Transformation{bed->transformation}.get_offset().head<2>();
    }

    int finished{0};
    // For check_sequential_arrange(), whether the arrange would succeed.
    bool applied{false};
    // Run check_sequential_arrange() instead of arrange_beds().
    bool check_only{false};
    // The result of check_sequential_arrange().
    std::optional<Biz::CheckedSequentialArrange> checked;

    const Domain::BedInstance* bed_of(const Domain::ModelInstance* instance) const
    {
        for (const auto& container : project->config_containers()) {
            for (const auto& bed_instance : container->bed_instances()) {
                if (std::ranges::find(bed_instance->model_instances, instance)
                    != bed_instance->model_instances.end())
                {
                    return bed_instance.get();
                }
            }
        }
        return nullptr;
    }

    std::vector<std::size_t> object_order() const
    {
        std::vector<std::size_t> ids;
        for (const Domain::ModelObject* object : project->model().objects) {
            ids.push_back(object->id().id);
        }
        return ids;
    }

    // The collision check of the slicing, for each bed, on the model the slicing gets (see
    // Print::update()): the printable instances of that bed only, the objects without them
    // removed, transformed into the coordinates of the bed.
    void check_beds_printable() const
    {
        check_beds_printable(*config_container);
    }

    void check_beds_printable(const Domain::ConfigContainer& container) const
    {
        const Domain::ConfigPack config{container.build_print_config()};
        const Sequential::PrinterGeometry geometry{
            sequential_printer_geometry(std::get<Domain::ConfigPackFDM>(config))
        };
        for (const auto& bed_instance : container.bed_instances()) {
            INFO("bed " << bed_instance->index());
            const Domain::Model& original{project->model()};
            Domain::Model model{original};
            REQUIRE(model.objects.size() == original.objects.size());
            const Domain::Transform3d to_bed{
                Domain::Transformation{bed_instance->transformation}.get_matrix().inverse()
            };
            std::size_t on_bed_count{0};
            for (std::size_t i{}; i < model.objects.size(); ++i) {
                Domain::ModelInstancePtrs kept;
                for (std::size_t j{}; j < model.objects[i]->instances.size(); ++j) {
                    const Domain::ModelInstance* source{original.objects[i]->instances[j]};
                    Domain::ModelInstance* instance{model.objects[i]->instances[j]};
                    if (instance->is_printable()
                        && std::ranges::find(bed_instance->model_instances, source)
                            != bed_instance->model_instances.end())
                    {
                        instance->set_transformation(
                            Domain::
                                Transformation{to_bed * instance->get_transformation().get_matrix()}
                        );
                        kept.push_back(instance);
                    }
                }
                on_bed_count += kept.size();
                model.objects[i]->instances = kept;
            }
            std::erase_if(
                model.objects,
                [](const Domain::ModelObject* object) { return object->instances.empty(); }
            );
            std::size_t printable_on_bed{0};
            for (const Domain::ModelInstance* instance : bed_instance->model_instances) {
                printable_on_bed += instance->is_printable() ? 1 : 0;
            }
            CHECK(on_bed_count == printable_on_bed);
            CHECK(check_sequential_conflict(model, geometry) == std::nullopt);
        }
    }

    std::string previous_resources_dir{resources_dir()};
    SequentialArrangeEventsListener sequential_listener;
};

} // namespace

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Arrange is sequential only with complete_objects",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    CHECK(arrange_interactor.is_sequential(project_id, config_container->id().id));
    set_complete_objects(false);
    CHECK_FALSE(arrange_interactor.is_sequential(project_id, config_container->id().id));
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of all beds prints a tall object last",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    const Domain::ModelInstance* short_box{add_box(20., 10.)};
    REQUIRE(object_order().back() == short_box->get_object()->id().id);

    arrange_all();

    CHECK(sequential_listener.errors.empty());
    CHECK(applied);
    CHECK(project->unplaced_model_instances().empty());
    CHECK(object_order().back() == tall->get_object()->id().id);
    CHECK(bed_of(tall) != nullptr);
    CHECK(bed_of(tall) == bed_of(short_box));
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange keeps the instances of an object together and adds beds",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // Two of these instances do not fit one bed.
    const Domain::ModelInstance* large{add_box(cube_size, 30.)};
    add_overlapping_instances(large, 2);
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    const std::size_t beds_before{config_container->bed_instances().size()};

    arrange_all();

    CHECK(sequential_listener.errors.empty());
    CHECK(project->unplaced_model_instances().empty());
    CHECK(config_container->bed_instances().size() > beds_before);
    for (const Domain::ModelInstance* instance : large->get_object()->instances) {
        CHECK(bed_of(instance) != nullptr);
    }
    CHECK(bed_of(tall) != nullptr);
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of the selected bed orders its objects",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    add_box(20., 10.);
    const Domain::BedInstance* bed{bed_of(tall)};
    REQUIRE(bed);
    const std::size_t beds_before{config_container->bed_instances().size()};

    arrange_bed(*bed);

    CHECK(sequential_listener.errors.empty());
    CHECK(config_container->bed_instances().size() == beds_before);
    CHECK(object_order().back() == tall->get_object()->id().id);
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of a bed refuses objects with instances on other beds",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* instance{add_box(20., 10.)};
    const Domain::ModelInstance* other{add_overlapping_instances(instance, 1).front()};
    const Domain::BedInstance* bed{bed_of(instance)};
    REQUIRE(bed);

    // Move the second instance to a new bed.
    const Domain::BedInstance& new_bed{
        scene_interactor.add_bed_instance(config_container->id().id)
    };
    const Domain::Vec3d shift{
        Domain::Transformation{new_bed.transformation}.get_offset()
        - Domain::Transformation{bed->transformation}.get_offset()
    };
    scene_interactor.transform_instances(
        {{instance_ref(other), Domain::Vec2d{(other->get_offset() + shift).head<2>()}, 0.}}
    );
    REQUIRE(bed_of(other) == &new_bed);

    const std::vector<std::size_t> order_before{object_order()};
    const Domain::Vec3d offset_before{instance->get_offset()};

    arrange_bed(*bed_of(instance));

    CHECK(
        sequential_listener.errors == std::vector{Biz::SequentialArrangeError::InstancesOnOtherBeds}
    );
    // Nothing changed: the arrange dialog takes no undo snapshot, which would drop the redo
    // history.
    CHECK_FALSE(applied);
    CHECK(instance->get_offset().isApprox(offset_before));
    CHECK(object_order() == order_before);
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of the selection covers all beds of the printer",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    using App::Plater::arrange_scope;
    using App::Plater::ArrangeCommand;
    using App::Plater::ArrangeScope;

    // The commands of the dialog and the shortcuts. In sequential mode, the selection of objects
    // is ignored (Shift+A, Shift+D); the selected beds stay the selected beds (D).
    CHECK(arrange_scope(ArrangeCommand::All, true) == ArrangeScope::PrinterBeds);
    CHECK(arrange_scope(ArrangeCommand::Selection, true) == ArrangeScope::PrinterBeds);
    CHECK(arrange_scope(ArrangeCommand::SelectedBeds, true) == ArrangeScope::SelectedBeds);
    CHECK(
        arrange_scope(ArrangeCommand::SelectionOnSelectedBeds, true) == ArrangeScope::PrinterBeds
    );
    CHECK(arrange_scope(ArrangeCommand::All, false) == ArrangeScope::PrinterBeds);
    CHECK(arrange_scope(ArrangeCommand::Selection, false) == ArrangeScope::SelectionOnPrinterBeds);
    CHECK(arrange_scope(ArrangeCommand::SelectedBeds, false) == ArrangeScope::SelectedBeds);
    CHECK(
        arrange_scope(ArrangeCommand::SelectionOnSelectedBeds, false)
        == ArrangeScope::SelectionOnSelectedBeds
    );

    // Two copies of an object on two beds; the first bed and one copy are selected.
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    const Domain::ModelInstance* tall_copy{add_overlapping_instances(tall, 1).front()};
    const Domain::ModelInstance* short_box{add_box(20., 10.)};
    const Domain::BedInstance* bed{bed_of(tall)};
    REQUIRE(bed);
    const Domain::BedInstance& new_bed{
        scene_interactor.add_bed_instance(config_container->id().id)
    };
    move_to_bed(tall_copy, new_bed, offset_on_bed(tall));
    REQUIRE(bed_of(tall_copy) == &new_bed);
    REQUIRE(config_container->bed_instances().size() >= 2);
    scene_interactor.set_object_selection(
        {Biz::Scene::SelectionMode::Instance, {instance_ref(tall)}}
    );

    // As the arrange gizmo runs each scope.
    const auto run{
        [&](const ArrangeCommand command)
        {
            switch (arrange_scope(command, true)) {
            case ArrangeScope::PrinterBeds:
                arrange_all();
                break;
            case ArrangeScope::SelectedBeds:
                arrange_bed(*bed);
                break;
            default:
                FAIL("The sequential arrange ignores the selection");
            }
        }
    };

    SECTION("Shift+D arranges all beds of the printer")
    {
        run(ArrangeCommand::SelectionOnSelectedBeds);
        CHECK(sequential_listener.errors.empty());
        CHECK(applied);
        CHECK(bed_of(tall) != nullptr);
        CHECK(bed_of(tall_copy) != nullptr);
        CHECK(bed_of(short_box) != nullptr);
        check_beds_printable();
    }

    SECTION("Shift+A arranges all beds of the printer")
    {
        run(ArrangeCommand::Selection);
        CHECK(sequential_listener.errors.empty());
        CHECK(applied);
        check_beds_printable();
    }

    SECTION("D arranges the selected bed only, which the copy on the other bed refuses")
    {
        const Domain::Vec3d copy_before{tall_copy->get_offset()};
        run(ArrangeCommand::SelectedBeds);
        CHECK(
            sequential_listener.errors
            == std::vector{Biz::SequentialArrangeError::InstancesOnOtherBeds}
        );
        CHECK_FALSE(applied);
        CHECK(tall_copy->get_offset().isApprox(copy_before));
    }
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange reports an object too large for the bed",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* huge{add_cube(2.0)};
    const Domain::Vec3d offset_before{huge->get_offset()};
    const std::size_t beds_before{config_container->bed_instances().size()};

    arrange_all();

    CHECK(sequential_listener.errors == std::vector{Biz::SequentialArrangeError::ObjectTooLarge});
    CHECK_FALSE(applied);
    CHECK(huge->get_offset().isApprox(offset_before));
    CHECK(config_container->bed_instances().size() == beds_before);
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange names an object out of the coordinate range",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // A 1000 mm bed of a printer without gantry data: the generic gantry spans the bed on both
    // sides of the nozzle. A 300 mm box taller than the clearance height fits the bed, but with
    // the gantry it leaves the range of coordinates of the solver, among other objects.
    {
        Domain::Preset::SelectedPreset& preset{config_container->mutable_selected_preset()};
        Domain::ConfigPack config{preset.config()};
        auto& fdm{std::get<Domain::ConfigPackFDM>(config)};
        fdm.printer.items.opt("printer_model").set(std::string{});
        fdm.printer.items.opt("printer_notes").set(std::string{});
        fdm.printer.items.opt("bed_shape")
            .set(std::vector<Domain::Vec2d>{{0., 0.}, {1000., 0.}, {1000., 1000.}, {0., 1000.}});
        fdm.printer.items.opt("extruder_clearance_height").set(20.);
        preset = Domain::Preset::SelectedPreset::make(preset.metadata(), config);
    }
    add_cube(0.5);
    const Domain::ElementRefs refs{scene_interactor.new_object_from_mesh(
        Domain::TriangleMesh{Biz::Algorithms::TriangleMesh::make_cube(300., 300., 30.)},
        "Wide"
    )};
    REQUIRE(refs.size() == 1);
    const Domain::ModelInstance* wide{
        project->find_instance_by_id(refs.front().object_id, refs.front().instance_id)
    };
    REQUIRE(wide);
    add_cube(0.5);
    const Domain::Vec3d offset_before{wide->get_offset()};

    arrange_all();

    CHECK(sequential_listener.out_of_range_objects == std::vector<std::string>{"Wide"});
    CHECK(sequential_listener.errors.empty());
    CHECK_FALSE(applied);
    CHECK(wide->get_offset().isApprox(offset_before));
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange names an object whose mesh is beyond the coordinate range",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // A 20 mm box whose mesh lies 2200 mm from the origin of its instance, beyond the range of the
    // scaled coordinates (about 2147 mm). Its hull would wrap before the solver sees it.
    const Domain::ModelInstance* far{add_box(20., 20.)};
    Domain::ModelObject* object{nullptr};
    for (Domain::ModelObject* candidate : project->model().objects) {
        if (candidate == far->get_object()) {
            object = candidate;
        }
    }
    REQUIRE(object);
    object->name = "Far";
    object->volumes.front()->set_offset(Domain::Vec3d{2200., 0., 0.});
    object->invalidate_bounding_box();
    const Domain::Vec3d offset_before{far->get_offset()};

    arrange_all();

    CHECK(sequential_listener.out_of_range_objects == std::vector<std::string>{"Far"});
    CHECK(sequential_listener.errors.empty());
    CHECK_FALSE(applied);
    CHECK(far->get_offset().isApprox(offset_before));
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of beds with transformed copies split between them",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // Copies of one object rotated and scaled, which do not fit one bed, and other objects.
    const Domain::ModelInstance* large{add_box(cube_size * 0.8, 15.)};
    const std::vector<const Domain::ModelInstance*> copies{add_overlapping_instances(large, 2)};
    scene_interactor.transform_instances(
        {{instance_ref(copies[0]), copies[0]->get_offset().head<2>(), M_PI / 6.}}
    );
    {
        Domain::ModelInstance* scaled_copy{const_cast<Domain::ModelInstance*>(copies[1])};
        Domain::Transformation transformation{scaled_copy->get_transformation()};
        transformation.set_scaling_factor(Domain::Vec3d{0.6, 0.8, 1.});
        scaled_copy->set_transformation(transformation);
    }
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    const Domain::ModelInstance* middle{add_box(30., 60.)};
    add_overlapping_instances(middle, 1);

    arrange_all();

    REQUIRE(sequential_listener.errors.empty());
    CHECK(applied);
    CHECK(project->unplaced_model_instances().empty());
    std::set<const Domain::BedInstance*> beds_of_copies;
    for (const Domain::ModelInstance* instance : large->get_object()->instances) {
        CHECK(bed_of(instance) != nullptr);
        beds_of_copies.insert(bed_of(instance));
    }
    CHECK(beds_of_copies.size() > 1);
    CHECK(bed_of(tall) != nullptr);
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of a bed refuses to split an object when the printer has other beds",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // Two of these instances do not fit one bed.
    const Domain::ModelInstance* large{add_box(cube_size, 30.)};
    const Domain::ModelInstance* copy{add_overlapping_instances(large, 1).front()};
    const Domain::BedInstance* bed{bed_of(large)};
    REQUIRE(bed);
    REQUIRE(bed_of(copy) == bed);
    scene_interactor.add_bed_instance(config_container->id().id);
    const std::size_t beds_before{config_container->bed_instances().size()};
    const Domain::Vec3d offset_before{large->get_offset()};
    const Domain::Vec3d copy_offset_before{copy->get_offset()};

    arrange_bed(*bed);

    CHECK(sequential_listener.errors == std::vector{Biz::SequentialArrangeError::ScattersObject});
    CHECK_FALSE(applied);
    CHECK(config_container->bed_instances().size() == beds_before);
    CHECK(large->get_offset().isApprox(offset_before));
    CHECK(copy->get_offset().isApprox(copy_offset_before));
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of a bed puts an object that fits only alone on a new bed",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // A square 1 mm smaller than the bed fits it only alone: the arrange gives it a bed of its
    // own. Arranging one bed of two, the new bed is added; the other bed keeps its object.
    const double side{cube_size / 0.7 - 1.};
    const Domain::ModelInstance* small{add_box(20., 10.)};
    const Domain::ModelInstance* large{add_box(side, 10.)};
    const Domain::BedInstance* bed{bed_of(large)};
    REQUIRE(bed);
    REQUIRE(bed_of(small) == bed);
    const Domain::BedInstance& other_bed{
        scene_interactor.add_bed_instance(config_container->id().id)
    };
    const Domain::ModelInstance* other{add_box(20., 10.)};
    move_to_bed(other, other_bed, Domain::Vec2d{50., 50.});
    REQUIRE(bed_of(other) == &other_bed);
    const Domain::Vec3d other_offset_before{other->get_offset()};
    const std::size_t beds_before{config_container->bed_instances().size()};

    arrange_bed(*bed);

    CHECK(sequential_listener.errors.empty());
    CHECK(applied);
    CHECK(config_container->bed_instances().size() == beds_before + 1);
    CHECK(bed_of(small) == bed);
    REQUIRE(bed_of(large) != nullptr);
    CHECK(bed_of(large) != bed);
    CHECK(bed_of(large) != &other_bed);
    CHECK(bed_of(other) == &other_bed);
    CHECK(other->get_offset().isApprox(other_offset_before));
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of a bed refuses instances that fit only alone when the printer has other beds",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // Two instances of a square 1 mm smaller than the bed: one bed each. Arranging one bed of two
    // refuses that (the object would be split between beds); on the only bed, beds are added.
    const double side{cube_size / 0.7 - 1.};
    const Domain::ModelInstance* large{add_box(side, 10.)};
    const Domain::ModelInstance* copy{add_overlapping_instances(large, 1).front()};
    const Domain::BedInstance* bed{bed_of(large)};
    REQUIRE(bed);
    REQUIRE(bed_of(copy) == bed);

    SECTION("The printer has another bed: refused, nothing moves")
    {
        scene_interactor.add_bed_instance(config_container->id().id);
        const std::size_t beds_before{config_container->bed_instances().size()};
        const Domain::Vec3d offset_before{large->get_offset()};
        const Domain::Vec3d copy_offset_before{copy->get_offset()};

        arrange_bed(*bed);

        CHECK(
            sequential_listener.errors == std::vector{Biz::SequentialArrangeError::ScattersObject}
        );
        CHECK_FALSE(applied);
        CHECK(config_container->bed_instances().size() == beds_before);
        CHECK(large->get_offset().isApprox(offset_before));
        CHECK(copy->get_offset().isApprox(copy_offset_before));
    }

    SECTION("The only bed: new beds are added for the instances")
    {
        const std::size_t beds_before{config_container->bed_instances().size()};
        REQUIRE(beds_before == 1);

        arrange_bed(*bed);

        CHECK(sequential_listener.errors.empty());
        CHECK(applied);
        // The cube of the fixture on the arranged bed, then a new bed for each instance.
        CHECK(config_container->bed_instances().size() == 3);
        REQUIRE(bed_of(large) != nullptr);
        REQUIRE(bed_of(copy) != nullptr);
        CHECK(bed_of(large) != bed_of(copy));
        check_beds_printable();
    }
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange moves the unprintable instances of an arranged bed to a new bed",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* printable{add_box(20., 10.)};
    const Domain::ModelInstance* unprintable{add_box(20., 10.)};
    REQUIRE(bed_of(unprintable) != nullptr);
    move_to_bed(unprintable, *bed_of(unprintable), Domain::Vec2d{40., 50.});
    const_cast<Domain::ModelInstance*>(unprintable)->printable = false;
    const Domain::Vec2d position_before{offset_on_bed(unprintable)};
    const Domain::BedInstance* bed_before{bed_of(unprintable)};

    arrange_all();

    CHECK(sequential_listener.errors.empty());
    CHECK(applied);
    REQUIRE(bed_of(printable) != nullptr);
    REQUIRE(bed_of(unprintable) != nullptr);
    CHECK(bed_of(printable) == bed_before);
    CHECK(bed_of(unprintable) != bed_of(printable));
    CHECK(offset_on_bed(unprintable).isApprox(position_before));
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange drops the result when another project was selected meanwhile",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // Two of these do not fit one bed: the result adds a bed.
    const Domain::ModelInstance* large{add_box(cube_size, 30.)};
    const Domain::ModelInstance* other{add_box(cube_size, 30.)};
    const std::vector<std::size_t> order_before{object_order()};
    const Domain::Vec3d offset_before{large->get_offset()};
    const Domain::Vec3d other_offset_before{other->get_offset()};
    const std::size_t beds_before{config_container->bed_instances().size()};

    std::vector<Biz::BedToArrange> beds;
    Domain::ConstModelInstanceList instances;
    for (const auto& bed_instance : config_container->bed_instances()) {
        beds.push_back(
            {Domain::BedRef{config_container->id().id, bed_instance->id().id},
             bed_instance->index()}
        );
        instances.insert(
            instances.end(),
            bed_instance->model_instances.begin(),
            bed_instance->model_instances.end()
        );
    }
    const Domain::ModelInstanceList& unplaced{
        scene_interactor.unplaced_model_instances(project_id)
    };
    instances.insert(instances.end(), unplaced.begin(), unplaced.end());

    start_arrange_beds(beds, config_container->id().id, instances);
    const Domain::SelectionId other_project{project_interactor.new_project()};
    project_interactor.select_project(other_project);
    REQUIRE(scene_interactor.selected_project_id() == other_project);
    wait_for_arrange();

    CHECK_FALSE(applied);
    CHECK(object_order() == order_before);
    CHECK(large->get_offset().isApprox(offset_before));
    CHECK(other->get_offset().isApprox(other_offset_before));
    CHECK(config_container->bed_instances().size() == beds_before);
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange leaves the instances on the beds of other printers",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    const Domain::ModelInstance* short_box{add_box(20., 10.)};

    const Domain::SelectionId second_printer_id{project_interactor.add_config_container()};
    Domain::ConfigContainer& second_printer{*project->find_config_container(second_printer_id)};
    set_complete_objects(second_printer, true);
    REQUIRE(!second_printer.bed_instances().empty());
    const Domain::BedInstance& second_bed{*second_printer.bed_instances().front()};
    const Domain::Vec2d second_bed_min{second_printer.bed().contour_aabb().min};
    const Domain::Vec2d second_bed_size{second_printer.bed().contour_aabb_extent()};

    SECTION("The instances there are not moved")
    {
        const Domain::ModelInstance* tall_there{add_overlapping_instances(tall, 1).front()};
        move_to_bed(tall_there, second_bed, second_bed_min + second_bed_size / 2.);
        REQUIRE(bed_of(tall_there) == &second_bed);
        const Domain::Vec3d there_before{tall_there->get_offset()};

        arrange_all();

        CHECK(sequential_listener.errors.empty());
        CHECK(applied);
        CHECK(sequential_listener.kept_other_printers == 1);
        CHECK(tall_there->get_offset().isApprox(there_before));
        CHECK(bed_of(tall_there) == &second_bed);
        CHECK(object_order().back() == tall->get_object()->id().id);
        check_beds_printable();
    }

    SECTION("The order of the objects there is kept")
    {
        // The other printer prints the tall object first, the arrange here wants it last.
        const Domain::ModelInstance* tall_there{add_overlapping_instances(tall, 1).front()};
        const Domain::ModelInstance* short_there{add_overlapping_instances(short_box, 1).front()};
        move_to_bed(
            tall_there,
            second_bed,
            second_bed_min + Domain::Vec2d{second_bed_size.x() / 2., second_bed_size.y() * 0.8}
        );
        move_to_bed(
            short_there,
            second_bed,
            second_bed_min + Domain::Vec2d{second_bed_size.x() / 2., second_bed_size.y() * 0.2}
        );
        REQUIRE(bed_of(tall_there) == &second_bed);
        REQUIRE(bed_of(short_there) == &second_bed);
        const std::vector<std::size_t> order_before{object_order()};
        const Domain::Vec3d tall_before{tall->get_offset()};

        arrange_all();

        CHECK(
            sequential_listener.errors
            == std::vector{Biz::SequentialArrangeError::OtherPrinterOrder}
        );
        CHECK_FALSE(applied);
        CHECK(object_order() == order_before);
        CHECK(tall->get_offset().isApprox(tall_before));
    }
    SECTION("An unprintable copy there does not count for the order")
    {
        // The other printer prints only the tall object, so its print order does not change.
        const Domain::ModelInstance* tall_there{add_overlapping_instances(tall, 1).front()};
        const Domain::ModelInstance* short_there{add_overlapping_instances(short_box, 1).front()};
        move_to_bed(
            tall_there,
            second_bed,
            second_bed_min + Domain::Vec2d{second_bed_size.x() / 2., second_bed_size.y() * 0.8}
        );
        move_to_bed(
            short_there,
            second_bed,
            second_bed_min + Domain::Vec2d{second_bed_size.x() / 2., second_bed_size.y() * 0.2}
        );
        const_cast<Domain::ModelInstance*>(short_there)->printable = false;
        REQUIRE(bed_of(tall_there) == &second_bed);
        REQUIRE(bed_of(short_there) == &second_bed);
        const Domain::Vec3d tall_there_before{tall_there->get_offset()};
        const Domain::Vec3d short_there_before{short_there->get_offset()};

        arrange_all();

        CHECK(sequential_listener.errors.empty());
        CHECK(applied);
        CHECK(sequential_listener.kept_other_printers == 1);
        CHECK(object_order().back() == tall->get_object()->id().id);
        CHECK(tall_there->get_offset().isApprox(tall_there_before));
        CHECK(short_there->get_offset().isApprox(short_there_before));
        CHECK(bed_of(short_there) == &second_bed);
        check_beds_printable();
        check_beds_printable(second_printer);
    }
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange keeps the objects on a round bed off the origin",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // A round bed of 200 mm centered at (150, 150), selected as a printer preset sets it.
    const Domain::Vec2d center{150., 150.};
    const double radius{100.};
    Domain::Vec2ds circle;
    for (int i{}; i < 72; ++i) {
        const double angle{2. * M_PI * i / 72.};
        circle.emplace_back(center + radius * Domain::Vec2d{std::cos(angle), std::sin(angle)});
    }
    {
        Domain::Preset::SelectedPreset& preset{config_container->mutable_selected_preset()};
        Domain::ConfigPack config{preset.config()};
        std::get<Domain::ConfigPackFDM>(config).printer.items.opt("bed_shape").set(circle);
        preset = Domain::Preset::SelectedPreset::make(preset.metadata(), config);
    }
    scene_interactor.on_preset_selection_changed(
        project_id,
        config_container->id().id,
        Biz::Preset::PresetItemType::PrinterPreset
    );
    REQUIRE(config_container->bed().contour().size() == circle.size());

    const Domain::ModelInstance* tall{add_box(20., 30.)};
    const Domain::ModelInstance* short_box{add_box(20., 10.)};

    arrange_all();

    CHECK(sequential_listener.errors.empty());
    CHECK(applied);
    for (const Domain::ModelObject* object : project->model().objects) {
        for (const Domain::ModelInstance* instance : object->instances) {
            INFO("object " << object->id().id);
            const Domain::BedInstance* bed{bed_of(instance)};
            REQUIRE(bed);
            const Domain::Vec2d bed_offset{
                Domain::Transformation{bed->transformation}.get_offset().head<2>()
            };
            const Domain::BoundingBox3d box{
                Biz::Algorithms::ModelObject::instance_bounding_box(*object, *instance)
            };
            const Domain::Vec2d min{box.min.head<2>() - bed_offset};
            const Domain::Vec2d max{box.max.head<2>() - bed_offset};
            for (const Domain::Vec2d& corner :
                 {min, max, Domain::Vec2d{min.x(), max.y()}, Domain::Vec2d{max.x(), min.y()}})
            {
                CHECK((corner - center).norm() <= radius + 1e-3);
            }
        }
    }
    CHECK(bed_of(tall) != nullptr);
    CHECK(bed_of(short_box) != nullptr);
    check_beds_printable();
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Sequential arrange of nothing printable changes nothing",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    for (Domain::ModelObject* object : project->model().objects) {
        for (Domain::ModelInstance* instance : object->instances) {
            instance->printable = false;
        }
    }
    const std::vector<std::size_t> order_before{object_order()};
    const std::size_t beds_before{config_container->bed_instances().size()};

    arrange_all();

    CHECK(sequential_listener.errors.empty());
    // Not applied: the arrange dialog takes no undo snapshot.
    CHECK_FALSE(applied);
    CHECK(object_order() == order_before);
    CHECK(config_container->bed_instances().size() == beds_before);
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Checking the sequential arrange changes nothing",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    check_only = true;
    const auto offsets{
        [this]()
        {
            std::vector<Domain::Vec3d> result;
            for (const Domain::ModelObject* object : project->model().objects) {
                for (const Domain::ModelInstance* instance : object->instances) {
                    result.push_back(instance->get_offset());
                }
            }
            return result;
        }
    };

    SECTION("An arrange that succeeds")
    {
        // The arrange would print the tall box last, and put the large copies on new beds.
        add_box(20., 180.);
        add_box(20., 10.);
        const Domain::ModelInstance* large{add_box(cube_size, 30.)};
        add_overlapping_instances(large, 1);
        const std::vector<std::size_t> order_before{object_order()};
        const std::vector<Domain::Vec3d> offsets_before{offsets()};
        const std::size_t beds_before{config_container->bed_instances().size()};

        arrange_all();

        CHECK(sequential_listener.errors.empty());
        CHECK(applied);
        CHECK(object_order() == order_before);
        CHECK(offsets() == offsets_before);
        CHECK(config_container->bed_instances().size() == beds_before);
    }

    SECTION("An object too large for the bed")
    {
        const Domain::ModelInstance* huge{add_cube(2.0)};
        const Domain::Vec3d offset_before{huge->get_offset()};

        arrange_all();

        CHECK(
            sequential_listener.errors == std::vector{Biz::SequentialArrangeError::ObjectTooLarge}
        );
        CHECK_FALSE(applied);
        CHECK(huge->get_offset().isApprox(offset_before));
    }

    SECTION("A refusal of the result")
    {
        // As "refuses to split an object": the check covers the refusals after the solver.
        const Domain::ModelInstance* large{add_box(cube_size, 30.)};
        add_overlapping_instances(large, 1);
        const Domain::BedInstance* bed{bed_of(large)};
        REQUIRE(bed);
        scene_interactor.add_bed_instance(config_container->id().id);

        arrange_bed(*bed);

        CHECK(
            sequential_listener.errors == std::vector{Biz::SequentialArrangeError::ScattersObject}
        );
        CHECK_FALSE(applied);
    }

    SECTION("A printer that is not sequential")
    {
        set_complete_objects(false);
        add_box(20., 10.);
        const std::vector<Domain::Vec3d> offsets_before{offsets()};

        arrange_all();

        CHECK(applied);
        CHECK(offsets() == offsets_before);
    }
}

namespace {

// Records the jobs that the job manager reports, e.g. a sequential arrange that runs the solver.
struct JobRecorder : Biz::Platform::JobManager::IJobManagerStatusChangedListener
{
    void on_job_manager_status_changed(
        const Biz::Platform::JobManager::JobManagerStatus& status
    ) override
    {
        for (const auto& [name, progress] : status) {
            names.insert(name);
        }
    }

    std::set<std::string> names;
};

} // namespace

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Applying a checked sequential arrange tells a refusal from nothing to place",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    const Domain::ModelInstance* box{add_box(20., 10.)};
    check_only = true;
    arrange_all();
    REQUIRE(sequential_listener.errors.empty());
    REQUIRE(checked.has_value());
    REQUIRE(checked->result != nullptr);
    REQUIRE_FALSE(checked->result->placements.empty());

    using Biz::CheckedSequentialArrangeOutcome;
    const Domain::Vec3d offset_before{box->get_offset()};
    const std::vector<std::size_t> order_before{object_order()};

    // A valid result without placements, under the keys of the checked one.
    Biz::CheckedSequentialArrange empty{*checked};
    empty.result = std::make_shared<const SequentialArrangeResult>();
    CHECK(
        arrange_interactor.apply_checked_sequential_arrange_outcome(empty)
        == CheckedSequentialArrangeOutcome::NothingToPlace
    );
    CHECK_FALSE(arrange_interactor.apply_checked_sequential_arrange(empty));

    // The same empty result is refused when it cannot be applied.
    Biz::CheckedSequentialArrange other_project{empty};
    other_project.project_id = Domain::INVALID_ID;
    CHECK(
        arrange_interactor.apply_checked_sequential_arrange_outcome(other_project)
        == CheckedSequentialArrangeOutcome::Refused
    );
    Biz::CheckedSequentialArrange other_printer{empty};
    other_printer.config_container_id = std::numeric_limits<std::size_t>::max();
    CHECK(
        arrange_interactor.apply_checked_sequential_arrange_outcome(other_printer)
        == CheckedSequentialArrangeOutcome::Refused
    );
    Biz::CheckedSequentialArrange no_result{*checked};
    no_result.result.reset();
    CHECK(
        arrange_interactor.apply_checked_sequential_arrange_outcome(no_result)
        == CheckedSequentialArrangeOutcome::Refused
    );
    Biz::CheckedSequentialArrange other_project_placed{*checked};
    other_project_placed.project_id = Domain::INVALID_ID;
    CHECK(
        arrange_interactor.apply_checked_sequential_arrange_outcome(other_project_placed)
        == CheckedSequentialArrangeOutcome::Refused
    );

    // Nothing changed so far.
    CHECK(box->get_offset() == offset_before);
    CHECK(object_order() == order_before);

    // The checked result itself applies.
    CHECK(
        arrange_interactor.apply_checked_sequential_arrange_outcome(*checked)
        == CheckedSequentialArrangeOutcome::Applied
    );
    CHECK(sequential_listener.errors.empty());
}

TEST_CASE_METHOD(
    SequentialArrangeFixture,
    "Applying a checked sequential arrange does not solve again",
    "[ArrangeInteractor][SequentialArrange]"
)
{
    // The tall box is given first: the arrange prints it last. The large copies need a new bed.
    const Domain::ModelInstance* tall{add_box(20., 180.)};
    add_box(20., 10.);
    const Domain::ModelInstance* large{add_box(cube_size, 30.)};
    const Domain::ModelInstance* large_copy{add_overlapping_instances(large, 1).front()};
    const std::size_t beds_before{config_container->bed_instances().size()};

    check_only = true;
    arrange_all();
    REQUIRE(sequential_listener.errors.empty());
    REQUIRE(checked.has_value());
    REQUIRE(checked->result != nullptr);
    const SequentialArrangeResult& result{*checked->result};
    // Every instance is placed.
    std::size_t instance_count{};
    for (const Domain::ModelObject* object : project->model().objects) {
        instance_count += object->instances.size();
    }
    REQUIRE(result.placements.size() == instance_count);

    Biz::Platform::JobManager::JobManager& job_manager{
        Biz::Platform::PlatformServices::instance().job_manager()
    };
    REQUIRE_FALSE(job_manager.has_job("arrange"));
    JobRecorder job_recorder;
    job_manager.add_listener<Biz::Platform::JobManager::IJobManagerStatusChangedListener>(
        &job_recorder
    );

    // Synchronous: no job, and nothing dispatched. A solver could only answer through a job.
    CHECK(arrange_interactor.apply_checked_sequential_arrange(*checked));
    CHECK_FALSE(job_manager.has_job("arrange"));

    // The scene is the checked result: the positions on their beds and the print order.
    CHECK(sequential_listener.errors.empty());
    CHECK(config_container->bed_instances().size() == std::max(beds_before, result.bed_count));
    // The checked beds, then the beds added for the rest, in the order of the result.
    std::vector<const Domain::BedInstance*> result_beds;
    for (const Domain::BedRef& bed_ref : checked->target_beds) {
        result_beds.push_back(project->find_bed_instance_by_id(bed_ref.instance_id));
    }
    for (const auto& bed_instance : config_container->bed_instances()) {
        if (std::ranges::find(result_beds, bed_instance.get()) == result_beds.end()) {
            result_beds.push_back(bed_instance.get());
        }
    }
    REQUIRE(result_beds.size() >= result.bed_count);
    std::vector<std::size_t> expected_order;
    for (const SequentialArrangePlacement& placement : result.placements) {
        const Domain::ModelInstance* instance{project->find_instance_by_id(placement.instance_id)};
        REQUIRE(instance);
        CHECK(bed_of(instance) == result_beds[placement.bed]);
        CHECK(offset_on_bed(instance).isApprox(placement.position, 1e-6));
        const std::size_t object_id{instance->get_object()->id().id};
        if (std::ranges::find(expected_order, object_id) == expected_order.end()) {
            expected_order.push_back(object_id);
        }
    }
    CHECK(object_order() == expected_order);
    // On its bed, the tall box is printed last.
    std::size_t last_on_tall_bed{};
    for (const Domain::ModelObject* object : project->model().objects) {
        if (std::ranges::any_of(
                object->instances,
                [&](const Domain::ModelInstance* instance)
                { return bed_of(instance) == bed_of(tall); }
            ))
        {
            last_on_tall_bed = object->id().id;
        }
    }
    CHECK(last_on_tall_bed == tall->get_object()->id().id);
    CHECK(bed_of(large_copy) != bed_of(large));

    // Nothing else arrives later.
    const std::vector<std::size_t> order_after{object_order()};
    const Domain::Vec3d tall_offset{tall->get_offset()};
    {
        using namespace std::chrono_literals;
        const auto start{std::chrono::steady_clock::now()};
        while (std::chrono::steady_clock::now() - start < 500ms) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(1ms);
        }
    }
    CHECK(finished == 1);
    CHECK(job_recorder.names.empty());
    CHECK(object_order() == order_after);
    CHECK(tall->get_offset() == tall_offset);
    job_manager.remove_listener<Biz::Platform::JobManager::IJobManagerStatusChangedListener>(
        &job_recorder
    );
}
