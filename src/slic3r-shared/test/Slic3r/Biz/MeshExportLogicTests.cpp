#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MeshBoolean.hpp"
#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/MeshExportLogic.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelInstance.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace Slic3r;
namespace TM = Biz::Algorithms::TriangleMesh;

namespace {

/// Records the warnings, answers nothing else.
struct WarningRecorder final : Biz::IMessageDialogProvider
{
    void show_yesno_dialog(const std::string&, const std::string&, const YesNoCallback&) override {}

    void show_rich_yesno_dialog(
        const std::string&,
        const std::string&,
        const std::string&,
        const YesNoCallback&,
        const CheckBoxCheckedCallback&
    ) override
    {}

    void show_yesnocancel_dialog(
        const std::string&,
        const std::string&,
        const Button&,
        const Button&,
        const Button&
    ) override
    {}

    void show_info_dialog(const std::string&, const std::string&, bool) override {}

    void show_warning_dialog(const std::string& text, const std::string&) override
    {
        warnings.push_back(text);
    }

    void show_error_dialog(const std::string& text, const std::string&) override
    {
        errors.push_back(text);
    }

    std::optional<Biz::StepLoadDialogResult>
    show_load_step_dialog(const std::string&, double, double, bool) override
    {
        return std::nullopt;
    }

    std::vector<std::string> warnings;
    std::vector<std::string> errors;
};

struct MeshExportFixture
{
    MeshExportFixture()
    {
        set_data_dir(Tests::get_datadir().string());
        project_interactor.preset_interactor().load_preset_bundle(
            Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor.new_project();
    }

    Domain::Transform3d offset(const Domain::Vec3d& offset) const
    {
        Domain::Transform3d trafo = Domain::Transform3d::Identity();
        trafo.translate(offset);
        return trafo;
    }

    /// An object of one model part placed as an import places it: centered, instance at (100, 100, 10).
    Domain::ModelObject& add_imported_object(Domain::TriangleMesh mesh, const std::string& name)
    {
        Domain::ModelObject& object = *model.add_object();
        Biz::Algorithms::ModelObject::
            add_volume(&object, std::move(mesh), Domain::ModelVolumeType::MODEL_PART)
                ->name = name;
        Biz::Algorithms::ModelObject::center_around_origin(object);
        object.add_instance()->set_offset(Domain::Vec3d(100., 100., 10.));
        return object;
    }

    void add_negative_volume(
        Domain::ModelObject& object,
        const indexed_triangle_set& its,
        const Domain::Transform3d& trafo,
        const std::string& name
    )
    {
        Domain::ModelVolume& volume = *Biz::Algorithms::ModelObject::add_volume(
            &object,
            TM::construct(its),
            Domain::ModelVolumeType::NEGATIVE_VOLUME
        );
        volume.name = name;
        volume.set_transformation(trafo);
    }

    /// Put the object into the project, select its instance and export it as the menu item does.
    /// @return The exported file loaded as the import loads it.
    Domain::TriangleMesh export_object(Domain::ModelObject& object, const std::string& file_name)
    {
        const Domain::ElementRefs refs = scene_interactor.add_new_objects({&object});
        REQUIRE(refs.size() == 1);
        scene_interactor.set_object_selection({Biz::Scene::SelectionMode::Instance, refs});

        const boost::filesystem::path path = temp.path() / file_name;
        REQUIRE(Biz::MeshExportLogic::export_selection(path, scene_interactor, &dialogs));

        auto loaded = Biz::load_stl(path.string());
        REQUIRE(loaded.has_value());
        return std::move(*loaded);
    }

    Domain::Workbench workbench;
    App::Platform::StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Biz::ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    Biz::Scene::SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};

    Tests::TestTempDir temp;
    Domain::Model model;
    WarningRecorder dialogs;
};

} // namespace

TEST_CASE_METHOD(
    MeshExportFixture,
    "Negative volumes added in rounds of STL export and import are all subtracted",
    "[MeshExportLogic]"
)
{
    // The measured chain of #251: a cube, then each round one negative volume, export and import.
    struct Round
    {
        indexed_triangle_set negative;
        Domain::Vec3d offset;
        double removed_volume; // approximately, mm3
    };

    const std::vector<Round> rounds{
        {TM::its_make_cylinder(3., 12.), {-8., 0., -6.}, 282.7},
        {TM::its_make_cube(5., 5., 12.), {2., -2.5, -6.}, 250.},
        {TM::its_make_cylinder(2., 12.), {10., 5., -6.}, 125.7},
        {TM::its_make_cylinder(1.7, 30.), {-12.31, -6.13, -15.}, 90.8},
        {TM::its_make_cylinder(1.3, 30.), {5.71, 7.29, -15.}, 53.1},
        {TM::its_make_cylinder(1.1, 30.), {-3.33, 7.77, -15.}, 38.},
    };

    Domain::TriangleMesh imported = TM::make_cube(30., 20., 10.);
    double volume                 = 6000.;
    for (size_t i = 0; i < rounds.size(); ++i) {
        INFO("export " << i + 1);
        Domain::ModelObject& object =
            add_imported_object(std::move(imported), "import" + std::to_string(i));
        add_negative_volume(
            object,
            rounds[i].negative,
            offset(rounds[i].offset),
            "negative" + std::to_string(i + 1)
        );

        imported = export_object(object, "round" + std::to_string(i + 1) + ".stl");
        volume -= rounds[i].removed_volume;

        CHECK(dialogs.warnings.empty());
        CHECK(Domain::its_volume(imported.its) == Catch::Approx(volume).margin(2.));
        // A self-intersecting file could not be merged with the negative volume of the next round.
        CHECK_FALSE(Biz::CGAL::Algorithms::MeshBoolean::cgal::does_self_intersect(imported));
        volume = Domain::its_volume(imported.its);
    }
}

TEST_CASE_METHOD(
    MeshExportFixture,
    "The fallback warning names the part that cannot be merged",
    "[MeshExportLogic]"
)
{
    // The corner (10, 10, 10) of the cube pushed through the bottom face: a real self-intersection.
    indexed_triangle_set pierced = TM::its_make_cube(10., 10., 10.);
    std::ranges::max_element(pierced.vertices, {}, [](const Domain::Vec3f& v) { return v.sum(); })
        ->z() = -5.f;

    Domain::ModelObject& object = add_imported_object(TM::construct(pierced), "pierced part");
    add_negative_volume(object, TM::its_make_cylinder(1., 20.), offset({0., 0., -10.}), "hole");

    export_object(object, "pierced.stl");

    REQUIRE(dialogs.warnings.size() == 1);
    CHECK_THAT(dialogs.warnings.front(), Catch::Matchers::ContainsSubstring("pierced part"));
    CHECK_THAT(
        dialogs.warnings.front(),
        Catch::Matchers::ContainsSubstring("Only positive parts will be exported")
    );
}
