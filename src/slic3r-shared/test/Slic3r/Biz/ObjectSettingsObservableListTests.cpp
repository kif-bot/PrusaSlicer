#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/ObjectSettingsObservableList.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"

#include "Slic3r/Directories.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <typeinfo>
#include <string>

using namespace Slic3r;
using namespace Slic3r::Biz;

namespace TriMesh = Slic3r::Biz::Algorithms::TriangleMesh;

namespace {

/**
 * @brief Object A with two parts and object B with one part.
 */
struct WipeIntoObjectsFixture
{
    WipeIntoObjectsFixture()
    {
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        // Setting a value takes an undo snapshot.
        project_interactor.set_undo_provider(std::make_unique<NoopUndoProvider>());
        project_interactor.new_project();

        const Domain::Project& project = project_interactor.selected_project();
        const auto bed_center          = project.bed_container().beds().front()->center();
        const auto add_object          = [&](double x_offset) -> Domain::ModelObject&
        {
            scene_interactor.new_object_from_mesh(
                Domain::TriangleMesh{TriMesh::make_cube(20, 20, 20)}
            );
            Domain::Transform3d xform = Domain::Transform3d::Identity();
            xform.translate(Domain::Vec3d{bed_center.x() - 10 + x_offset, bed_center.y() - 10, 0});
            scene_interactor.transform_selection(xform.matrix());
            return *project.model().objects.back();
        };
        a = &add_object(-20);
        // A part of an object with a single part is selected as the object.
        scene_interactor.add_volume_from_mesh(
            Domain::TriangleMesh{TriMesh::make_cube(5, 5, 5)},
            Domain::ModelVolumeType::MODEL_PART
        );
        REQUIRE(a->volumes.size() == 2);
        b = &add_object(20);

        set_print_value("wipe_tower", true);
        set_print_value("complete_objects", false);
        set_print_value("spiral_vase", false);
    }

    /// Edited through the print settings like in the sidebar or the print settings dialog.
    void set_print_value(const std::string& name, bool value)
    {
        const Domain::Project& project = project_interactor.selected_project();
        const Domain::ConfigContainer* config_container{
            project.find_config_container(a->instances.front()->get_last_bed().config_container_id)
        };
        REQUIRE(config_container);
        const auto* print_settings{
            std::get_if<Domain::PrintSettings>(&config_container->selected_preset().print.values)
        };
        REQUIRE(print_settings);
        const Domain::ConfigItem& print_item{print_settings->items.opt(name)};
        project_interactor.preset_interactor()
            .set_item_value(print_item, Domain::ConfigValue{value});
        REQUIRE(print_item.get<bool>() == value);
    }

    static Domain::ElementRef instance(const Domain::ModelObject& object)
    {
        return {object.id().id, object.instances.front()->id().id};
    }

    void select_instances(const Scene::ObjectSelection::ElementRefs& elements)
    {
        scene_interactor.set_object_selection({Scene::SelectionMode::Instance, elements});
    }

    void select_part(const Domain::ModelObject& object)
    {
        scene_interactor.set_object_selection(
            {Scene::SelectionMode::Volume,
             {{object.id().id, object.instances.front()->id().id, object.volumes.front()->id().id}}}
        );
        if (object.volumes.size() > 1) {
            REQUIRE(scene_interactor.object_selection().mode == Scene::SelectionMode::Volume);
        }
    }

    void set_wipe_into_objects(Domain::ModelObject& object, bool value)
    {
        // Edited through the object settings like the checkbox in the sidebar.
        select_instances({instance(object)});
        project_interactor.preset_interactor().set_item_value(
            object.object_settings.items.opt("wipe_into_objects"),
            Domain::ConfigValue{value}
        );
    }

    std::shared_ptr<ObjectSettingsObservableList> list() const
    {
        return project_interactor.preset_interactor()
            .object_settings_interactor()
            .object_observable_list()
            .lock();
    }

    const OverrideItem& item(const std::string& name) const
    {
        const std::shared_ptr<ObjectSettingsObservableList> list{this->list()};
        REQUIRE(list);
        for (size_t index = 0; index < list->size(); ++index) {
            if (list->at(index).name == name) {
                return list->at(index);
            }
        }
        FAIL("No item " << name);
        return list->at(0);
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};
    Domain::ModelObject* a{nullptr};
    Domain::ModelObject* b{nullptr};
};

const std::string
    extruder_keys[]{"extruder", "perimeter_extruder", "infill_extruder", "solid_infill_extruder"};

} // namespace

TEST_CASE_METHOD(
    WipeIntoObjectsFixture,
    "Object settings: extruders of an object with wipe into this object are unused",
    "[ObjectSettings]"
)
{
    select_instances({instance(*a)});
    for (const std::string& key : extruder_keys) {
        INFO(key);
        CHECK_FALSE(item(key).unused_by_wipe_into_objects);
    }

    set_wipe_into_objects(*a, true);

    SECTION("Object")
    {
        for (const std::string& key : extruder_keys) {
            INFO(key);
            CHECK(item(key).unused_by_wipe_into_objects);
        }
        CHECK_FALSE(item("wipe_into_objects").unused_by_wipe_into_objects);
        CHECK_FALSE(item("support_material_extruder").unused_by_wipe_into_objects);
        CHECK_FALSE(item("fill_density").unused_by_wipe_into_objects);

        // Only the extruder assignments are flagged. The sidebar rows of the other items, for
        // example the std::optional<int> ones that manage their own enabled state, keep it.
        const std::shared_ptr<ObjectSettingsObservableList> list{this->list()};
        size_t optional_items{0};
        for (size_t index = 0; index < list->size(); ++index) {
            const OverrideItem& other{list->at(index)};
            if (*other.config_item->def().type == typeid(std::optional<int>)) {
                ++optional_items;
            }
            if (std::ranges::find(extruder_keys, other.name) == std::end(extruder_keys)) {
                INFO(other.name);
                CHECK_FALSE(other.unused_by_wipe_into_objects);
            }
        }
        CHECK(optional_items > 0);
    }

    SECTION("Turned off again")
    {
        set_wipe_into_objects(*a, false);
        for (const std::string& key : extruder_keys) {
            INFO(key);
            CHECK_FALSE(item(key).unused_by_wipe_into_objects);
        }
    }

    SECTION("Part of the object")
    {
        select_part(*a);
        for (const std::string& key : extruder_keys) {
            INFO(key);
            CHECK(item(key).unused_by_wipe_into_objects);
        }
    }

    SECTION("Another object")
    {
        select_instances({instance(*b)});
        CHECK_FALSE(item("extruder").unused_by_wipe_into_objects);
        select_part(*b);
        CHECK_FALSE(item("extruder").unused_by_wipe_into_objects);
    }

    SECTION("Without the wipe tower")
    {
        // The objects are printed by their own extruders when those are on the layer.
        set_print_value("wipe_tower", false);
        for (const std::string& key : extruder_keys) {
            INFO(key);
            CHECK_FALSE(item(key).unused_by_wipe_into_objects);
        }
        select_part(*a);
        CHECK_FALSE(item("extruder").unused_by_wipe_into_objects);

        set_print_value("wipe_tower", true);
        CHECK(item("extruder").unused_by_wipe_into_objects);
        select_instances({instance(*a)});
        CHECK(item("extruder").unused_by_wipe_into_objects);
    }

    SECTION("Sequential printing")
    {
        set_print_value("complete_objects", true);
        CHECK_FALSE(item("extruder").unused_by_wipe_into_objects);
        set_print_value("complete_objects", false);
        CHECK(item("extruder").unused_by_wipe_into_objects);
    }

    SECTION("Spiral vase")
    {
        set_print_value("spiral_vase", true);
        CHECK_FALSE(item("extruder").unused_by_wipe_into_objects);
    }

    SECTION("Both objects, one without wipe into this object")
    {
        // The settings still apply to B.
        select_instances({instance(*a), instance(*b)});
        CHECK_FALSE(item("extruder").unused_by_wipe_into_objects);
        set_wipe_into_objects(*b, true);
        select_instances({instance(*a), instance(*b)});
        CHECK(item("extruder").unused_by_wipe_into_objects);
    }
}

TEST_CASE_METHOD(
    WipeIntoObjectsFixture,
    "Object settings: no object settings are kept from a previous part selection",
    "[ObjectSettings]"
)
{
    set_wipe_into_objects(*a, true);
    select_part(*a);
    REQUIRE(list()->find_object_value("extruder") != nullptr);

    // The object may be gone by the next selection, so its settings must not be used any more.
    select_instances({});
    CHECK(list()->find_object_value("extruder") == nullptr);
    CHECK(list()->size() == 0);
}
