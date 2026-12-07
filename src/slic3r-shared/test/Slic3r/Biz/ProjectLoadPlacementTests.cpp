#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/BedGeometry.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"

#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace fs = boost::filesystem;

using Slic3r::Biz::IProjectsChangedListener;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::JobManager;
using Slic3r::Domain::SelectionId;
using Slic3r::Domain::Transform3d;
using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Vec3d;

namespace {

struct ProjectLoadPlacementFixture
{
    ProjectLoadPlacementFixture() : m_previous_data_dir(Slic3r::data_dir())
    {
        using namespace Slic3r::Biz;

        boost::nowide::nowide_filesystem();
        PlatformServices::instance().set_secret_store(std::make_unique<SecretStoreDummy>());
        PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        PlatformServices::instance().set_job_manager(std::make_unique<JobManager>(dispatcher));
        // Saving a project removes its backup, which is in the data directory.
        Slic3r::set_data_dir((temp.path() / "data").string());

        // The printers of the application with their bed models, which are bigger than the print
        // area and not centred on it.
        Slic3r::Biz::Scene::BedGeometry::set_resolver(
            [](const std::string& path) { return std::string{TEST_RESOURCES_DIR} + path; }
        );

        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
        project_interactor->preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(fs::path{TEST_RESOURCES_DIR})
        );
        project_interactor->new_project();
    }

    ~ProjectLoadPlacementFixture()
    {
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();

        PlatformServices::instance().set_app_instance_message_handler(nullptr);
        PlatformServices::instance().set_job_manager(nullptr);
        Slic3r::Biz::Scene::BedGeometry::set_resolver(nullptr);
        Slic3r::set_data_dir(m_previous_data_dir);
    }

    Slic3r::Domain::Project& selected_project()
    {
        return workbench.project(project_interactor->selected_project_id());
    }

    struct LoadResult final : public IProjectsChangedListener
    {
        void on_project_loaded(SelectionId project_id) override
        {
            loaded = project_id;
        }

        void on_project_load_failed(const std::string&) override
        {
            failed = true;
        }

        std::optional<SelectionId> loaded;
        bool failed{false};
    };

    /**
     * @brief Loads the project file the way the application opens it and returns the project.
     */
    Slic3r::Domain::Project& load(const fs::path& path)
    {
        LoadResult result;
        project_interactor->add_listener<IProjectsChangedListener>(&result);
        project_interactor->load_project(path);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!result.loaded && !result.failed && std::chrono::steady_clock::now() < deadline) {
            dispatcher.dispatch_enqueued();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        project_interactor->remove_listener<IProjectsChangedListener>(&result);
        REQUIRE(result.loaded.has_value());
        return workbench.project(*result.loaded);
    }

    /**
     * @brief Selects a printer model of the bundle for the selected printer group.
     */
    void select_printer(const std::string& printer_id, const std::string& base_model)
    {
        auto& presets                                   = project_interactor->preset_interactor();
        Slic3r::Domain::Preset::HwPrinterConfig printer = presets.current_printer_config();
        if (printer.printer_id == printer_id) {
            return;
        }
        printer.printer_id = printer_id;
        printer.model      = {.model = printer_id, .base_model = base_model};
        printer.id.clear();
        printer.name.clear();
        printer.short_name.clear();
        const auto selected = presets.select_external_printer_config(printer);
        INFO((selected ? std::string{} : selected.error()));
        REQUIRE(selected.has_value());
        REQUIRE(presets.current_printer_config().printer_id == printer_id);
    }

    /**
     * @brief Adds a cube and moves it to the centre of the given bed.
     */
    void add_cube_at_bed_centre(const Slic3r::Domain::ConfigContainer& cc, std::size_t bed_index)
    {
        constexpr double side                      = 20.;
        Slic3r::Biz::Scene::SceneInteractor& scene = project_interactor->scene_interactor();
        scene.new_object_from_mesh(
            Slic3r::Domain::
                TriangleMesh{Slic3r::Biz::Algorithms::TriangleMesh::make_cube(side, side, side)}
        );
        const Slic3r::Domain::ModelInstance& instance =
            *selected_project().model().objects.back()->instances.front();
        const Vec3d target{bed_centre(cc, bed_index) - Vec3d{side / 2., side / 2., 0.}};
        Transform3d move{Transform3d::Identity()};
        move.translate(target - instance.get_offset());
        scene.transform_selection(move.matrix());
    }

    static Vec3d bed_centre(const Slic3r::Domain::ConfigContainer& cc, std::size_t bed_index)
    {
        const Vec2d centre = cc.bed().center();
        return cc.bed_instances().at(bed_index)->transformation.get_offset()
            + Vec3d{centre.x(), centre.y(), 0.};
    }

    Tests::TestTempDir temp;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    std::unique_ptr<ProjectInteractor> project_interactor;

private:
    std::string m_previous_data_dir;
};

} // namespace

TEST_CASE_METHOD(
    ProjectLoadPlacementFixture,
    "Objects keep their place on every bed of every printer after a save and a load",
    "[ProjectLoadPlacement]"
)
{
    const std::vector<std::string> printers = GENERATE(
        std::vector<std::string>{"COREONE"},
        std::vector<std::string>{"MK4S", "COREONEL"},
        std::vector<std::string>{"COREONEL", "MK4S"},
        std::vector<std::string>{"MK4S", "MK4S", "COREONE"},
        std::vector<std::string>{"COREONE", "COREONEL", "MK4S"}
    );
    const auto base_model = [](const std::string& printer)
    { return printer == "MK4S" ? std::string{"MK4"} : std::string{"COREONE"}; };
    const std::size_t bed_count     = GENERATE(1u, 2u);
    const std::size_t printer_count = printers.size();
    CAPTURE(printers, bed_count);

    select_printer(printers.front(), base_model(printers.front()));
    for (std::size_t i = 1; i < printer_count; ++i) {
        project_interactor->add_config_container();
        select_printer(printers[i], base_model(printers[i]));
    }
    for (const auto& cc : selected_project().config_containers()) {
        while (cc->bed_instances().size() < bed_count) {
            project_interactor->scene_interactor().add_bed_instance(cc->id().id);
        }
    }

    std::vector<Vec3d> saved_offsets;
    std::vector<Vec3d> saved_beds;
    for (const auto& cc : selected_project().config_containers()) {
        for (std::size_t bed = 0; bed < bed_count; ++bed) {
            add_cube_at_bed_centre(*cc, bed);
            saved_beds.push_back(cc->bed_instances().at(bed)->transformation.get_offset());
            saved_offsets.push_back(
                selected_project().model().objects.back()->instances.front()->get_offset()
            );
        }
    }
    REQUIRE(selected_project().unplaced_model_instances().empty());

    const fs::path path = temp.path() / "beds.3mf";
    REQUIRE(
        project_interactor->save_project(project_interactor->selected_project_id(), path, {}).saved
    );

    const Slic3r::Domain::Project& loaded = load(path);
    REQUIRE(loaded.config_containers().size() == printer_count);
    REQUIRE(loaded.model().objects.size() == saved_offsets.size());
    CHECK(loaded.unplaced_model_instances().empty());

    std::size_t object = 0;
    for (const auto& cc : loaded.config_containers()) {
        REQUIRE(cc->bed_instances().size() == bed_count);
        for (std::size_t bed = 0; bed < bed_count; ++bed, ++object) {
            CAPTURE(object);
            const Vec3d bed_offset = cc->bed_instances().at(bed)->transformation.get_offset();
            const Vec3d offset = loaded.model().objects.at(object)->instances.front()->get_offset();
            CAPTURE(saved_beds[object].transpose(), bed_offset.transpose());
            CAPTURE(saved_offsets[object].transpose(), offset.transpose());
            // The object stays at its place on its bed, and the beds stay where they were saved.
            CHECK((offset - bed_offset).isApprox(saved_offsets[object] - saved_beds[object], 1e-6));
            CHECK(offset.isApprox(saved_offsets[object], 1e-6));
            CHECK(cc->bed_instances().at(bed)->model_instances.size() == 1);
        }
    }
}
