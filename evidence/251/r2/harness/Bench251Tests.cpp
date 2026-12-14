#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MeshBoolean.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/MergeObjectVolumes.hpp"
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
#include <chrono>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

using namespace Slic3r;
constexpr double PI = std::numbers::pi;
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


/// A sphere of 327680 faces (icosphere, 7 subdivisions), radius 20 mm.
indexed_triangle_set big_sphere() { return TM::its_make_sphere(20., 0.6 * PI / 180.); }

/// One vertex pushed through the opposite side: a thin spike, a real self-intersection with few pairs.
indexed_triangle_set spike_sphere()
{
    indexed_triangle_set its = big_sphere();
    std::ranges::max_element(its.vertices, {}, [](const Domain::Vec3f& v) { return v.x(); })->x() = -25.f;
    return its;
}

/// The cap x > 18 mm moved through the sphere to the other side: a real self-intersection with many pairs.
indexed_triangle_set cap_sphere()
{
    indexed_triangle_set its = big_sphere();
    for (Domain::Vec3f& v : its.vertices)
        if (v.x() > 18.f)
            v.x() -= 42.f;
    return its;
}

double seconds_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

TEST_CASE_METHOD(MeshExportFixture, "bench251 merge of a large self-intersecting part", "[.bench251]")
{
    for (const auto& [label, its] : {std::pair{"spike", spike_sphere()}, std::pair{"cap", cap_sphere()}}) {
        const Domain::TriangleMesh mesh = TM::construct(its);
        auto t0 = std::chrono::steady_clock::now();
        const bool si = Biz::CGAL::Algorithms::MeshBoolean::cgal::does_self_intersect(mesh);
        const double t_check = seconds_since(t0);

        Domain::ModelObject& object = add_imported_object(mesh, label);
        add_negative_volume(object, TM::its_make_cylinder(2., 60.), offset({0., 0., -30.}), "hole");
        t0 = std::chrono::steady_clock::now();
        const bool merged = Biz::CGAL::Algorithms::merge_object_volumes(object).has_value();
        const double t_merge = seconds_since(t0);
        std::printf("BENCH251 %s: faces %zu self-intersects %d | does_self_intersect %.3f s | merge_object_volumes %.3f s, merged %d\n",
            label, its.indices.size(), int(si), t_check, t_merge, int(merged));
#ifdef BENCH251_REPAIR
        indexed_triangle_set copy = its;
        t0 = std::chrono::steady_clock::now();
        const bool repaired = Biz::CGAL::Algorithms::MeshBoolean::cgal::repair_rounding_folds(copy);
        std::printf("BENCH251 %s: repair_rounding_folds %.3f s, repaired %d\n", label, seconds_since(t0), int(repaired));
#endif
    }
}

void bench_overlap(MeshExportFixture& f, const char* label, const Domain::Vec3d& hole_offset)
{
    Domain::ModelObject& object = f.add_imported_object(TM::construct(big_sphere()), "sphere");
    f.add_negative_volume(object, TM::its_make_cylinder(2., 60.), f.offset(hole_offset), "hole");
    object.add_instance()->set_offset(Domain::Vec3d(110., 100., 10.));

    const Domain::ElementRefs refs = f.scene_interactor.add_new_objects({&object});
    f.scene_interactor.set_object_selection({Biz::Scene::SelectionMode::Instance, refs});
    const boost::filesystem::path path = f.temp.path() / (std::string(label) + "-two.stl");
    auto t0 = std::chrono::steady_clock::now();
    REQUIRE(Biz::MeshExportLogic::export_selection(path, f.scene_interactor, &f.dialogs));
    const double t_two = seconds_since(t0);
    auto two = Biz::load_stl(path.string());
    REQUIRE(two.has_value());

    f.scene_interactor.set_object_selection({Biz::Scene::SelectionMode::Instance, {refs.front()}});
    const boost::filesystem::path path1 = f.temp.path() / (std::string(label) + "-one.stl");
    t0 = std::chrono::steady_clock::now();
    REQUIRE(Biz::MeshExportLogic::export_selection(path1, f.scene_interactor, &f.dialogs));
    const double t_one = seconds_since(t0);
    auto one = Biz::load_stl(path1.string());
    REQUIRE(one.has_value());
    namespace cgal = Biz::CGAL::Algorithms::MeshBoolean::cgal;
    std::printf("BENCH251 %s: two instances %.3f s, %zu faces | one instance %.3f s, %zu faces, file self-intersects %d | warnings %zu\n",
        label, t_two, two->its.indices.size(), t_one, one->its.indices.size(), int(cgal::does_self_intersect(*one)), f.dialogs.warnings.size());
}

} // namespace

TEST_CASE_METHOD(MeshExportFixture, "bench251 export of two overlapping instances", "[.bench251]")
{
    // The hole through the sphere: the boolean result folds when it is moved to the bed.
    bench_overlap(*this, "overlap, hole through the sphere", {0., 0., -30.});
    // The negative volume misses the sphere: the result is the sphere, without folds.
    bench_overlap(*this, "overlap, no folds", {40., 0., -30.});
}

#ifdef BENCH251_NEW
namespace {

/// The mesh the export writes for a single instance, before the repair of the rounding folds.
Domain::TriangleMesh export_mesh_before_repair(const Domain::ModelObject& object)
{
    Domain::TriangleMesh mesh = *Biz::CGAL::Algorithms::merge_object_volumes(object);
    mesh.transform(object.instances.front()->get_matrix(), true);
    mesh.translate(-object.origin_translation.cast<float>());
    return mesh;
}

void sweep(const char* label, const Domain::TriangleMesh& mesh)
{
    namespace cgal = Biz::CGAL::Algorithms::MeshBoolean::cgal;
    const bool si = cgal::does_self_intersect(mesh);
    std::printf("SWEEP251 %s: faces %zu self-intersects %d\n", label, mesh.its.indices.size(), int(si));
    if (!si)
        return;
    const double volume = Domain::its_volume(mesh.its);
    for (double t : {0.001, 0.01, 0.02, 0.05}) {
        indexed_triangle_set its = mesh.its;
        const bool ok = cgal::repair_rounding_folds(its, t);
        std::printf("SWEEP251 %s:   %.3f mm: %s, faces %zu, volume change %+.4f mm3\n", label, t, ok ? "accepted" : "rejected",
            its.indices.size(), Domain::its_volume(its) - volume);
    }
    indexed_triangle_set its = mesh.its;
    auto t0 = std::chrono::steady_clock::now();
    const bool ok = cgal::repair_rounding_folds(its);
    std::printf("SWEEP251 %s:   two-step: %s, faces %zu, volume change %+.4f mm3, %.3f s\n", label, ok ? "accepted" : "rejected",
        its.indices.size(), Domain::its_volume(its) - volume, seconds_since(t0));
}

} // namespace

TEST_CASE_METHOD(MeshExportFixture, "bench251 threshold sweep on the export rounds", "[.bench251]")
{
    struct Round { indexed_triangle_set negative; Domain::Vec3d offset; };
    const std::vector<Round> rounds{
        {TM::its_make_cylinder(3., 12.), {-8., 0., -6.}},
        {TM::its_make_cube(5., 5., 12.), {2., -2.5, -6.}},
        {TM::its_make_cylinder(2., 12.), {10., 5., -6.}},
        {TM::its_make_cylinder(1.7, 30.), {-12.31, -6.13, -15.}},
        {TM::its_make_cylinder(1.3, 30.), {5.71, 7.29, -15.}},
        {TM::its_make_cylinder(1.1, 30.), {-3.33, 7.77, -15.}},
    };
    Domain::TriangleMesh imported = TM::make_cube(30., 20., 10.);
    for (size_t i = 0; i < rounds.size(); ++i) {
        Domain::ModelObject& object = add_imported_object(std::move(imported), "import" + std::to_string(i));
        add_negative_volume(object, rounds[i].negative, offset(rounds[i].offset), "negative" + std::to_string(i + 1));
        const Domain::TriangleMesh before = export_mesh_before_repair(object);
        const std::string label = "export " + std::to_string(i + 1) + " (x " + std::to_string(int((before.bounding_box().min.x() + before.bounding_box().max.x()) / 2)) + " mm)";
        sweep(label.c_str(), before);

        const Domain::ElementRefs refs = scene_interactor.add_new_objects({&object});
        scene_interactor.set_object_selection({Biz::Scene::SelectionMode::Instance, refs});
        const boost::filesystem::path path = temp.path() / ("round" + std::to_string(i + 1) + ".stl");
        REQUIRE(Biz::MeshExportLogic::export_selection(path, scene_interactor, &dialogs));
        auto loaded = Biz::load_stl(path.string());
        REQUIRE(loaded.has_value());
        imported = std::move(*loaded);
        std::printf("SWEEP251 export %zu written: self-intersects %d, warnings %zu\n", i + 1,
            int(Biz::CGAL::Algorithms::MeshBoolean::cgal::does_self_intersect(imported)), dialogs.warnings.size());
    }
}

TEST_CASE_METHOD(MeshExportFixture, "bench251 first round far from the origin", "[.bench251]")
{
    for (double x : {1000., 4000., 16000., 24000., 32000., 40000., 48000., 56000., 65000., 260000.}) {
        Domain::ModelObject& object = add_imported_object(TM::make_cube(30., 20., 10.), "cube");
        add_negative_volume(object, TM::its_make_cylinder(3., 12.), offset({-8., 0., -6.}), "hole");
        object.instances.front()->set_offset(Domain::Vec3d(x, x, 10.));
        const std::string label = "far " + std::to_string(int(x));
        sweep(label.c_str(), export_mesh_before_repair(object));
    }
}
#endif
