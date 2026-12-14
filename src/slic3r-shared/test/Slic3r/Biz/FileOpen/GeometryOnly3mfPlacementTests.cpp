#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/Bed.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/FileOpen/FileOpeningInteractor.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Biz/Scene/Selection.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Bed.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/VirtualExtruder.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include "ArchiveTestUtils.hpp"

#include <boost/nowide/filesystem.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <limits>
#include <numbers>
#include <chrono>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace Slic3r::Biz::FileOpen;
using Slic3r::Biz::FileOpen::Tests::write_zip;
using Slic3r::Domain::BoundingBox3d;
using Slic3r::Domain::Vec3d;

namespace fs = boost::filesystem;

namespace {

/**
 * @brief Mesh of an axis aligned box, as a 3MF object.
 *
 * @param triangle_attributes Extra attributes of the first triangles, e.g. paint_color="4".
 */
std::string box_object(
    int id,
    const std::string& name,
    const Vec3d& min,
    const Vec3d& size,
    const std::vector<std::string>& triangle_attributes = {}
)
{
    const Vec3d max = min + size;
    std::string vertices;
    for (int i = 0; i < 8; ++i) {
        vertices += fmt::format(
            "<vertex x=\"{}\" y=\"{}\" z=\"{}\"/>",
            (i & 1) ? max.x() : min.x(),
            (i & 2) ? max.y() : min.y(),
            (i & 4) ? max.z() : min.z()
        );
    }
    // Outward oriented faces of the box with the vertex numbering above.
    static constexpr int faces[12][3] = {
        {0, 2, 3},
        {0, 3, 1},
        {4, 5, 7},
        {4, 7, 6},
        {0, 1, 5},
        {0, 5, 4},
        {2, 6, 7},
        {2, 7, 3},
        {0, 4, 6},
        {0, 6, 2},
        {1, 3, 7},
        {1, 7, 5},
    };
    std::string triangles;
    for (std::size_t i = 0; i < std::size(faces); ++i) {
        const std::string attributes =
            i < triangle_attributes.size() ? " " + triangle_attributes[i] : std::string{};
        triangles += fmt::format(
            "<triangle v1=\"{}\" v2=\"{}\" v3=\"{}\"{}/>",
            faces[i][0],
            faces[i][1],
            faces[i][2],
            attributes
        );
    }
    return fmt::format(
        "<object id=\"{}\" name=\"{}\" type=\"model\"><mesh><vertices>{}</vertices>"
        "<triangles>{}</triangles></mesh></object>",
        id,
        name,
        vertices,
        triangles
    );
}

/**
 * @brief A 3MF without any PrusaSlicer configuration, like the CAD programs write it: the meshes
 * are in world coordinates and the build items have no transformation.
 *
 * @param built_count Only the first boxes are built, the others are only resources (e.g. reference
 *                    bodies). All boxes are built by default.
 */
fs::path write_geometry_only_3mf(
    const fs::path& file,
    const std::vector<std::pair<Vec3d, Vec3d>>& boxes,
    std::size_t built_count                             = std::numeric_limits<std::size_t>::max(),
    const std::vector<std::string>& triangle_attributes = {}
)
{
    std::string objects;
    std::string items;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        objects += box_object(
            int(i) + 1,
            "Body" + std::to_string(i + 1),
            boxes[i].first,
            boxes[i].second,
            triangle_attributes
        );
        if (i < built_count) {
            items += fmt::format("<item objectid=\"{}\"/>", i + 1);
        }
    }
    const std::string model =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<model xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" unit=\"millimeter\" "
        "xml:lang=\"en-US\"><resources>"
        + objects
        + "</resources><build>"
        + items
        + "</build></model>";
    const std::string content_types =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>"
        "</Types>";
    const std::string rels =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" "
        "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/></Relationships>";
    return write_zip(
        file,
        {{"[Content_Types].xml", content_types}, {"_rels/.rels", rels}, {"3D/3dmodel.model", model}}
    );
}

/**
 * @brief Answers every question the same way and counts the questions.
 */
struct AnsweringDialogProvider final : Slic3r::Biz::IMessageDialogProvider
{
    explicit AnsweringDialogProvider(bool answer) : answer(answer) {}

    void show_yesno_dialog(
        const std::string& title,
        const std::string&,
        const YesNoCallback& callback
    ) override
    {
        titles.push_back(title);
        callback(answer);
    }

    void show_rich_yesno_dialog(
        const std::string& title,
        const std::string&,
        const std::string&,
        const YesNoCallback& callback,
        const CheckBoxCheckedCallback&
    ) override
    {
        titles.push_back(title);
        callback(answer);
    }

    void show_yesnocancel_dialog(
        const std::string& title,
        const std::string&,
        const Button&,
        const Button& no,
        const Button&
    ) override
    {
        titles.push_back(title);
        no.second();
    }

    void show_info_dialog(const std::string& text, const std::string&, bool) override
    {
        infos.push_back(text);
    }

    void show_warning_dialog(const std::string&, const std::string&) override {}

    void show_error_dialog(const std::string&, const std::string&) override {}

    std::optional<Slic3r::Biz::StepLoadDialogResult>
    show_load_step_dialog(const std::string&, double, double, bool) override
    {
        return std::nullopt;
    }

    bool answer;
    std::vector<std::string> titles;
    std::vector<std::string> infos;
};

class DataDirScope
{
public:
    explicit DataDirScope(const fs::path& data_dir) : m_previous(Slic3r::data_dir())
    {
        Slic3r::set_data_dir(data_dir.string());
    }

    ~DataDirScope()
    {
        Slic3r::set_data_dir(m_previous);
    }

    DataDirScope(const DataDirScope&)            = delete;
    DataDirScope& operator=(const DataDirScope&) = delete;

private:
    std::string m_previous;
};

struct GeometryOnly3mfFixture
{
    ::Tests::TestTempDir temp;
    DataDirScope data_dir{::Tests::get_datadir()};
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    ::Tests::JobManagerScope job_manager_scope{dispatcher};
    std::unique_ptr<Slic3r::Biz::ProjectInteractor> project_interactor;

    GeometryOnly3mfFixture()
    {
        using namespace Slic3r::Biz;

        boost::nowide::nowide_filesystem();
        Slic3r::set_temp_dir(temp.path());
        Platform::PlatformServices::instance().set_secret_store(
            std::make_unique<SecretStoreDummy>()
        );
        Platform::PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
        project_interactor->preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(::Tests::get_datadir())
        );
        project_interactor->set_undo_provider(std::make_unique<NoopUndoProvider>());
        project_interactor->new_project();
    }

    ~GeometryOnly3mfFixture()
    {
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();
        Slic3r::Biz::Platform::PlatformServices::instance().set_app_instance_message_handler(
            nullptr
        );
        Slic3r::set_temp_dir({});
    }

    Slic3r::Domain::Project& selected_project()
    {
        return project_interactor->selected_project();
    }

    /**
     * @brief Opens the file by drag and drop (as a project) or by the menu import (as geometry).
     */
    void open(const fs::path& file, bool as_geometry)
    {
        std::optional<FileLoadResult> result;
        project_interactor->file_opening_interactor().open(
            {file},
            {.as_geometry = as_geometry},
            [&result](FileLoadResult r) { result = r; }
        );
        REQUIRE(::Tests::dispatch_until(dispatcher, [&result] { return result.has_value(); }));
        REQUIRE(*result == FileLoadResult::Loaded);
        // The added objects are arranged after the import.
        bool arranged = false;
        project_interactor->arrange_interactor().run_when_added_arranged(
            [&arranged] { arranged = true; }
        );
        REQUIRE(::Tests::dispatch_until(dispatcher, [&arranged] { return arranged; }));
    }

    /**
     * @brief Three bodies of one assembly, stacked on each other, as in a CAD export.
     */
    fs::path write_stack(const std::string& name, std::size_t built_count = 3)
    {
        return write_geometry_only_3mf(
            temp.path() / name,
            {{Vec3d{-12.5, -12.5, 0.}, Vec3d{25., 25., 25.}},
             {Vec3d{-12.5, -12.5, 25.}, Vec3d{25., 25., 25.}},
             {Vec3d{-12.5, -12.5, 50.}, Vec3d{25., 25., 25.}}},
            built_count
        );
    }

    BoundingBox3d bounding_box(const Slic3r::Domain::ModelObject& object)
    {
        return Slic3r::Biz::Algorithms::ModelObject::instance_bounding_box(object, 0);
    }

    Vec3d bed_centre()
    {
        const Slic3r::Domain::ConfigContainer& cc = *selected_project().config_containers().front();
        const Slic3r::Domain::Vec2d centre        = cc.bed().center();
        return cc.bed_instances().front()->transformation.get_offset()
            + Vec3d{centre.x(), centre.y(), 0.};
    }
};

} // namespace

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "A 3MF without configuration far from the origin lands on the bed",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // Like a CAD export: the mesh keeps its place in the assembly, high above and beside the origin.
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "far.3mf",
        {{Vec3d{183., -140., 262.}, Vec3d{30., 40., 35.}}}
    );
    const bool as_geometry = GENERATE(false, true);
    CAPTURE(as_geometry);
    open(file, as_geometry);

    REQUIRE(selected_project().model().objects.size() == 1);
    const BoundingBox3d box = bounding_box(*selected_project().model().objects.front());
    CAPTURE(box.min.transpose(), box.max.transpose(), bed_centre().transpose());
    CHECK(box.min.z() == Catch::Approx(0.).margin(1e-6));
    CHECK(box.max.z() == Catch::Approx(35.).margin(1e-6));
    CHECK(selected_project().unplaced_model_instances().empty());
    if (!as_geometry) {
        // Opened as a project, the object is centred on the bed (nothing is arranged).
        const Vec3d centre = (box.min + box.max) / 2.;
        CHECK(centre.x() == Catch::Approx(bed_centre().x()).margin(1e-6));
        CHECK(centre.y() == Catch::Approx(bed_centre().y()).margin(1e-6));
    }
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "Stacked objects of a 3MF without configuration may load as one multi-part object",
    "[FileOpen][GeometryOnly3mf]"
)
{
    const fs::path file    = write_stack("stack.3mf");
    const bool as_geometry = GENERATE(false, true);
    const bool answer      = GENERATE(false, true);
    CAPTURE(as_geometry, answer);
    AnsweringDialogProvider dialogs{answer};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, as_geometry);
    project_interactor->set_dialog_provider(nullptr);

    const auto question =
        std::count(dialogs.titles.begin(), dialogs.titles.end(), "Multi-part object detected");
    CHECK(question == 1);

    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    if (answer) {
        // One object, its parts keep their places relative to each other, the object is on the bed.
        REQUIRE(objects.size() == 1);
        const Slic3r::Domain::ModelObject& object = *objects.front();
        REQUIRE(object.volumes.size() == 3);
        const BoundingBox3d box = bounding_box(object);
        CHECK(box.min.z() == Catch::Approx(0.).margin(1e-6));
        CHECK(box.max.z() == Catch::Approx(75.).margin(1e-6));
        for (std::size_t i = 0; i < 3; ++i) {
            CAPTURE(i);
            const BoundingBox3d part =
                Slic3r::Biz::Algorithms::ModelVolume::transformed_bounding_box(
                    *object.volumes[i],
                    object.instances.front()->get_matrix() * object.volumes[i]->get_matrix()
                );
            CHECK(part.min.z() == Catch::Approx(25. * double(i)).margin(1e-6));
            CHECK(part.min.x() == Catch::Approx(box.min.x()).margin(1e-6));
            CHECK(part.min.y() == Catch::Approx(box.min.y()).margin(1e-6));
        }
    } else {
        // Separate objects, each of them on the bed as in 2.9.
        REQUIRE(objects.size() == 3);
        for (const Slic3r::Domain::ModelObject* object : objects) {
            CHECK(bounding_box(*object).min.z() == Catch::Approx(0.).margin(1e-6));
        }
    }
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "Stacked objects of a 3MF added to an object become one part without a question",
    "[FileOpen][GeometryOnly3mf]"
)
{
    const fs::path file                        = write_stack("stack.3mf");
    Slic3r::Biz::Scene::SceneInteractor& scene = project_interactor->scene_interactor();
    scene.new_object_from_mesh(
        Slic3r::Domain::
            TriangleMesh{Slic3r::Biz::Algorithms::TriangleMesh::make_cube(20., 20., 20.)}
    );
    const Slic3r::Domain::ModelObject& object = *selected_project().model().objects.front();
    scene.set_object_selection(
        {Slic3r::Biz::Scene::SelectionMode::Instance,
         {Slic3r::Domain::ElementRef{object.id().id, object.instances.front()->id().id}}}
    );

    AnsweringDialogProvider dialogs{true};
    project_interactor->set_dialog_provider(&dialogs);
    std::optional<FileLoadResult> result;
    project_interactor->load_volumes_to_selected_object(
        {file},
        Slic3r::Domain::ModelVolumeType::MODEL_PART,
        [&result](FileLoadResult r) { result = r; }
    );
    REQUIRE(::Tests::dispatch_until(dispatcher, [&result] { return result.has_value(); }));
    project_interactor->set_dialog_provider(nullptr);

    CHECK(*result == FileLoadResult::Loaded);
    CHECK(dialogs.titles.empty());
    REQUIRE(selected_project().model().objects.size() == 1);
    REQUIRE(object.volumes.size() == 2);
    // The three boxes of 12 triangles each.
    CHECK(object.volumes.back()->mesh().facets_count() == 36);
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "A body of a 3MF which is not built does not make a multi-part object",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // The third body is only a resource, it is loaded as a non-printable object.
    const fs::path file    = write_stack("reference.3mf", 2);
    const bool as_geometry = GENERATE(false, true);
    CAPTURE(as_geometry);
    AnsweringDialogProvider dialogs{true};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, as_geometry);
    project_interactor->set_dialog_provider(nullptr);

    CHECK(
        std::count(dialogs.titles.begin(), dialogs.titles.end(), "Multi-part object detected") == 0
    );
    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    REQUIRE(objects.size() == 3);
    CHECK(
        std::count_if(
            objects.begin(),
            objects.end(),
            [](const Slic3r::Domain::ModelObject* object)
            { return !object->instances.front()->printable; }
        )
        == 1
    );
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "Objects of a project imported as geometry keep their heights",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // A project with an object on the bed and an object 10 mm above it, touching each other.
    Slic3r::Biz::Scene::SceneInteractor& scene = project_interactor->scene_interactor();
    for (int i = 0; i < 2; ++i) {
        scene.new_object_from_mesh(
            Slic3r::Domain::
                TriangleMesh{Slic3r::Biz::Algorithms::TriangleMesh::make_cube(20., 20., 20.)}
        );
    }
    {
        Slic3r::Domain::Model& model = selected_project().model();
        model.objects[0]->instances.front()->set_offset(Vec3d{100., 100., 0.});
        model.objects[1]->instances.front()->set_offset(Vec3d{100., 100., 10.});
        for (Slic3r::Domain::ModelObject* object : model.objects) {
            object->invalidate_bounding_box();
        }
    }
    const fs::path file = temp.path() / "project.3mf";
    REQUIRE(
        project_interactor->save_project(project_interactor->selected_project_id(), file, {}).saved
    );

    project_interactor->new_project();
    AnsweringDialogProvider dialogs{true};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, true);
    project_interactor->set_dialog_provider(nullptr);

    // Only 3MFs without configuration are asked about, the project's objects are not grounded.
    CHECK(
        std::count(dialogs.titles.begin(), dialogs.titles.end(), "Multi-part object detected") == 0
    );
    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    REQUIRE(objects.size() == 2);
    std::vector<double> min_z;
    for (const Slic3r::Domain::ModelObject* object : objects) {
        min_z.push_back(bounding_box(*object).min.z());
    }
    std::sort(min_z.begin(), min_z.end());
    CHECK(min_z[0] == Catch::Approx(0.).margin(1e-6));
    CHECK(min_z[1] == Catch::Approx(10.).margin(1e-6));
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "A body of a 3MF which is not built does not move the printable part off the bed",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // A reference body far from the printable part, which is not in the build.
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "far-reference.3mf",
        {{Vec3d{-10., -10., 0.}, Vec3d{20., 20., 20.}},
         {Vec3d{-400., -10., 0.}, Vec3d{20., 20., 20.}}},
        1
    );
    open(file, false);

    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    REQUIRE(objects.size() == 2);
    const auto printable = std::find_if(
        objects.begin(),
        objects.end(),
        [](const Slic3r::Domain::ModelObject* object)
        { return object->instances.front()->printable; }
    );
    REQUIRE(printable != objects.end());
    const BoundingBox3d box = bounding_box(**printable);
    const Vec3d centre      = (box.min + box.max) / 2.;
    CHECK(centre.x() == Catch::Approx(bed_centre().x()).margin(1e-6));
    CHECK(centre.y() == Catch::Approx(bed_centre().y()).margin(1e-6));
    CHECK(box.min.z() == Catch::Approx(0.).margin(1e-6));
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "A 3MF without configuration laid out on the bed keeps its layout",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // A plate of a wider printer: the first cube is on the bed, the second one beyond its edge.
    const Slic3r::Domain::ConfigContainer& cc = *selected_project().config_containers().front();
    const Slic3r::Domain::BoundingBox2d bed   = cc.bed().contour_aabb();
    const Vec3d on_bed{bed.min.x() + 30., bed.min.y() + 30., 0.};
    const Vec3d beyond{bed.max.x() + 60., bed.min.y() + 30., 0.};
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "wide.3mf",
        {{on_bed, Vec3d{20., 20., 20.}}, {beyond, Vec3d{20., 20., 20.}}}
    );
    open(file, false);

    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    REQUIRE(objects.size() == 2);
    const Vec3d bed_offset =
        selected_project()
            .config_containers()
            .front()
            ->bed_instances()
            .front()
            ->transformation.get_offset();
    const BoundingBox3d box = bounding_box(*objects.front());
    CHECK(box.min.x() == Catch::Approx(on_bed.x() + bed_offset.x()).margin(1e-6));
    CHECK(box.min.y() == Catch::Approx(on_bed.y() + bed_offset.y()).margin(1e-6));
    CHECK(box.min.z() == Catch::Approx(0.).margin(1e-6));
    // The cube on the bed stays printable, the other one is out of the bed.
    CHECK(selected_project().unplaced_model_instances().size() == 1);
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "An object of a 3MF without configuration partly below the bed stays sinking when opened",
    "[FileOpen][GeometryOnly3mf]"
)
{
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "sinking.3mf",
        {{Vec3d{-10., -10., -10.}, Vec3d{20., 20., 30.}}}
    );
    const bool as_geometry = GENERATE(false, true);
    CAPTURE(as_geometry);
    open(file, as_geometry);

    REQUIRE(selected_project().model().objects.size() == 1);
    const BoundingBox3d box = bounding_box(*selected_project().model().objects.front());
    // Opened, it keeps its height; imported, it is put on the bed as before.
    CHECK(box.min.z() == Catch::Approx(as_geometry ? 0. : -10.).margin(1e-6));
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "A 3MF without configuration around the origin is centred although a part lies on the bed",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // A CAD assembly around its origin, which is the corner of the bed: a housing reaches in front
    // of and beside the bed, a small part of it happens to lie on the bed.
    const Slic3r::Domain::ConfigContainer& cc = *selected_project().config_containers().front();
    const Slic3r::Domain::BoundingBox2d bed   = cc.bed().contour_aabb();
    const Vec3d origin{bed.min.x(), bed.min.y(), 0.};
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "assembly.3mf",
        {{origin + Vec3d{-18., -31., -54.}, Vec3d{38., 74., 97.}},
         {origin + Vec3d{18., 31., -51.}, Vec3d{2., 8., 8.}}}
    );
    AnsweringDialogProvider dialogs{false};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, false);
    project_interactor->set_dialog_provider(nullptr);

    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    REQUIRE(objects.size() == 2);
    // Every object is on the bed, as in 2.9 which centred such a file on the bed. (The housing,
    // partly below the bed, stays sinking.)
    CHECK(selected_project().unplaced_model_instances().empty());
    // The assembly keeps its XY layout and is centred on the bed.
    const BoundingBox3d housing = bounding_box(*objects[0]);
    const BoundingBox3d part    = bounding_box(*objects[1]);
    CHECK(part.min.x() - housing.min.x() == Catch::Approx(36.).margin(1e-6));
    CHECK(part.min.y() - housing.min.y() == Catch::Approx(62.).margin(1e-6));
    const Vec3d centre = (housing.min + housing.max) / 2.;
    CHECK(centre.x() == Catch::Approx(bed_centre().x()).margin(1e-6));
    CHECK(centre.y() == Catch::Approx(bed_centre().y()).margin(1e-6));
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "A 3MF without configuration wider than the bed keeps the object which lies on the bed",
    "[FileOpen][GeometryOnly3mf]"
)
{
    // A plate of a wider printer with its origin in the middle: the first cube lies in front of
    // the left edge of the bed, the second one on the bed. Centred, the plate would not fit.
    const Slic3r::Domain::ConfigContainer& cc = *selected_project().config_containers().front();
    const Slic3r::Domain::BoundingBox2d bed   = cc.bed().contour_aabb();
    const double width                        = bed.max.x() - bed.min.x();
    const Vec3d beside{bed.min.x() - 0.75 * width, bed.min.y() + 30., 0.};
    const Vec3d on_bed{bed.min.x() + 0.4 * width, bed.min.y() + 30., 0.};
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "wide-centred-origin.3mf",
        {{beside, Vec3d{20., 20., 20.}}, {on_bed, Vec3d{20., 20., 20.}}}
    );
    open(file, false);

    const std::vector<Slic3r::Domain::ModelObject*>& objects = selected_project().model().objects;
    REQUIRE(objects.size() == 2);
    const Vec3d bed_offset =
        selected_project()
            .config_containers()
            .front()
            ->bed_instances()
            .front()
            ->transformation.get_offset();
    const BoundingBox3d box = bounding_box(*objects[1]);
    CHECK(box.min.x() == Catch::Approx(on_bed.x() + bed_offset.x()).margin(1e-6));
    CHECK(box.min.y() == Catch::Approx(on_bed.y() + bed_offset.y()).margin(1e-6));
    // The cube on the bed stays printable, the other one is out of the bed.
    CHECK(selected_project().unplaced_model_instances().size() == 1);
}

namespace {

/**
 * @brief An object of a cube with its minimum corner at min, as read from a 3MF.
 */
void add_cube(Slic3r::Domain::Model& model, const Vec3d& min, const Vec3d& size)
{
    Slic3r::Domain::ModelObject* object = model.add_object();
    Slic3r::Biz::Algorithms::ModelObject::add_volume(
        object,
        Slic3r::Biz::Algorithms::TriangleMesh::make_cube(size.x(), size.y(), size.z())
    );
    object->add_instance()->set_offset(min);
}

Slic3r::Domain::Bed make_bed(Slic3r::Domain::BedType type, const Slic3r::Domain::Vec2ds& contour)
{
    return Slic3r::Domain::Bed::create(
        {type, contour, Slic3r::Biz::Algorithms::Bed::bed_contour_as_its(contour), 250.f}
    );
}

Slic3r::Domain::Bed make_round_bed()
{
    // 200 mm around the origin.
    Slic3r::Domain::Vec2ds contour;
    for (int i = 0; i < 72; ++i) {
        const double angle = 2. * std::numbers::pi * i / 72.;
        contour.emplace_back(100. * std::cos(angle), 100. * std::sin(angle));
    }
    return make_bed(Slic3r::Domain::BedType::Circle, contour);
}

Vec3d min_corner(const Slic3r::Domain::ModelObject& object)
{
    return Slic3r::Biz::Algorithms::ModelObject::instance_bounding_box(object, 0).min;
}

} // namespace

TEST_CASE(
    "A 3MF without configuration keeps its layout when centring would move a part off a round bed",
    "[GeometryOnly3mf]"
)
{
    const Slic3r::Domain::Bed bed = make_round_bed();
    const Slic3r::Domain::BedInstance bed_instance{bed};
    // The first cube is beside the bed, the second one on it. The assembly fits in the bounding
    // box of the bed, but centred, the second cube would reach beyond the round edge.
    Slic3r::Domain::Model model;
    add_cube(model, Vec3d{-120., -80., 0.}, Vec3d{10., 10., 10.});
    add_cube(model, Vec3d{65., 45., 0.}, Vec3d{10., 10., 10.});

    Slic3r::Biz::FileLoadingLogic::place_geometry_on_bed(model, bed.center(), &bed, &bed_instance);

    CHECK(min_corner(*model.objects[1]).x() == Catch::Approx(65.).margin(1e-6));
    CHECK(min_corner(*model.objects[1]).y() == Catch::Approx(45.).margin(1e-6));
}

TEST_CASE(
    "A 3MF without configuration reaching beside a round bed is centred when it fits on it",
    "[GeometryOnly3mf]"
)
{
    const Slic3r::Domain::Bed bed = make_round_bed();
    const Slic3r::Domain::BedInstance bed_instance{bed};
    Slic3r::Domain::Model model;
    add_cube(model, Vec3d{-110., -5., 0.}, Vec3d{10., 10., 10.});
    add_cube(model, Vec3d{-50., -5., 0.}, Vec3d{10., 10., 10.});

    Slic3r::Biz::FileLoadingLogic::place_geometry_on_bed(model, bed.center(), &bed, &bed_instance);

    // The 70 mm assembly is centred on the bed and keeps its layout.
    CHECK(min_corner(*model.objects[0]).x() == Catch::Approx(-35.).margin(1e-6));
    CHECK(min_corner(*model.objects[1]).x() == Catch::Approx(25.).margin(1e-6));
    CHECK(min_corner(*model.objects[1]).y() == Catch::Approx(-5.).margin(1e-6));
}

TEST_CASE(
    "A 3MF without configuration a little wider than the bed keeps its layout",
    "[GeometryOnly3mf]"
)
{
    const Slic3r::Domain::Bed bed = make_bed(
        Slic3r::Domain::BedType::Rectangle,
        {{0., 0.}, {200., 0.}, {200., 200.}, {0., 200.}}
    );
    const Slic3r::Domain::BedInstance bed_instance{bed};
    const double overhang = GENERATE(-1., 0.0008);
    CAPTURE(overhang);
    // The assembly is a little narrower than the bed, or a little wider: centred, it fits, or its
    // second box would reach a little beyond the right edge.
    Slic3r::Domain::Model model;
    add_cube(model, Vec3d{-50., 30., 0.}, Vec3d{20., 20., 20.});
    add_cube(model, Vec3d{130., 30., 0.}, Vec3d{20. + overhang, 20., 20.});

    Slic3r::Biz::FileLoadingLogic::place_geometry_on_bed(model, bed.center(), &bed, &bed_instance);

    // Centred, the assembly is also centred in Y.
    const bool centred = overhang < 0.;
    CHECK(min_corner(*model.objects[1]).x() == Catch::Approx(centred ? 180.5 : 130.).margin(1e-6));
    CHECK(min_corner(*model.objects[1]).y() == Catch::Approx(centred ? 90. : 30.).margin(1e-6));
}

TEST_CASE(
    "A 3MF without configuration keeps a rotated object below a round bed on it",
    "[GeometryOnly3mf]"
)
{
    const Slic3r::Domain::Bed bed = make_round_bed();
    const Slic3r::Domain::BedInstance bed_instance{bed};
    // A square prism rotated by 45 degrees below the bed: its footprint is the diamond (25, 0),
    // (60, 35), (95, 0), (60, -35), inside the round bed, its bounding box is not. A cube far
    // beside the bed.
    Slic3r::Domain::Model model;
    const double side = 35. * std::numbers::sqrt2;
    Slic3r::Domain::ModelObject* prism = model.add_object();
    Slic3r::Biz::Algorithms::ModelObject::add_volume(
        prism,
        Slic3r::Biz::Algorithms::TriangleMesh::make_cube(side, side, 10.)
    );
    Slic3r::Biz::Algorithms::ModelObject::center_around_origin(*prism);
    Slic3r::Domain::ModelInstance* rotated = prism->add_instance();
    rotated->set_rotation(Vec3d{0., 0., std::numbers::pi / 4.});
    rotated->set_offset(Vec3d{60., 0., -10.});
    add_cube(model, Vec3d{390., -5., 0.}, Vec3d{10., 10., 10.});

    Slic3r::Biz::FileLoadingLogic::place_geometry_on_bed(model, bed.center(), &bed, &bed_instance);

    // The file keeps its layout, the prism is put on the bed where it was.
    const Vec3d min = min_corner(*model.objects[0]);
    CHECK(min.x() == Catch::Approx(25.).margin(1e-3));
    CHECK(min.y() == Catch::Approx(-35.).margin(1e-3));
    CHECK(min.z() == Catch::Approx(0.).margin(1e-6));
}

TEST_CASE(
    "A 3MF without configuration is not centred when its wider base would then leave a round bed",
    "[GeometryOnly3mf]"
)
{
    const Slic3r::Domain::Bed bed = make_round_bed();
    const Slic3r::Domain::BedInstance bed_instance{bed};
    // A tapered solid below the bed: its base X = 80...90, Y = -25...25 at Z = -20, its top
    // X = 84...86, Y = -1...1 at Z = 0. Put on the bed, its base is on the bed. A small box
    // beside the bed makes the file reach beside it. Centred (moved by 7 mm in X), the top
    // still fits but the base, once the solid is put on the bed, crosses the edge.
    Slic3r::Domain::Model model;
    Slic3r::Domain::ModelObject* solid = model.add_object();
    std::vector<Slic3r::Domain::Vec3f> vertices{
        {80.f, -25.f, -20.f}, {90.f, -25.f, -20.f}, {90.f, 25.f, -20.f}, {80.f, 25.f, -20.f},
        {84.f, -1.f, 0.f},   {86.f, -1.f, 0.f},   {86.f, 1.f, 0.f},    {84.f, 1.f, 0.f},
    };
    std::vector<Slic3r::Domain::Index3> faces{
        {0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
        {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7},
    };
    Slic3r::Biz::Algorithms::ModelObject::add_volume(
        solid,
        Slic3r::Biz::Algorithms::TriangleMesh::construct(std::move(vertices), std::move(faces))
    );
    solid->add_instance();
    add_cube(model, Vec3d{-104., -1., 0.}, Vec3d{5., 2., 5.});

    Slic3r::Biz::FileLoadingLogic::place_geometry_on_bed(model, bed.center(), &bed, &bed_instance);

    // The file keeps its layout, the solid is put on the bed where it was.
    CHECK(min_corner(*model.objects[0]).x() == Catch::Approx(80.).margin(1e-3));
    CHECK(min_corner(*model.objects[0]).z() == Catch::Approx(0.).margin(1e-6));
    CHECK(min_corner(*model.objects[1]).x() == Catch::Approx(-104.).margin(1e-6));
}

// Fork issue #245: the painting of a BambuStudio file is kept as it is, also when it uses more
// tools than the printer, and the user is told once.
TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "The painting of a 3MF without configuration is kept and more tools than the printer are told once",
    "[FileOpen][GeometryOnly3mf][Painting]"
)
{
    // "4" is tool 1, "CC" is tool 15 (3 + 0xC) on the whole triangle.
    const bool above_printer = GENERATE(false, true);
    const bool as_geometry   = GENERATE(false, true);
    CAPTURE(above_printer, as_geometry);
    const std::string high_painting = above_printer ? "CC" : "4";
    const fs::path file             = write_geometry_only_3mf(
        temp.path() / "painted.3mf",
        {{Vec3d{0., 0., 0.}, Vec3d{20., 20., 20.}}},
        1,
        {"paint_color=\"4\"", "paint_color=\"" + high_painting + "\""}
    );
    AnsweringDialogProvider dialogs{false};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, as_geometry);
    project_interactor->set_dialog_provider(nullptr);

    REQUIRE(selected_project().model().objects.size() == 1);
    const Slic3r::Domain::ModelObject& object = *selected_project().model().objects.front();
    REQUIRE(object.volumes.size() == 1);
    const Slic3r::Domain::FacetsAnnotation& facets = object.volumes.front()->mm_segmentation_facets;
    CHECK(facets.get_triangle_as_string(0) == "4");
    CHECK(facets.get_triangle_as_string(1) == high_painting);
    CHECK(facets.get_triangle_as_string(2).empty());

    const std::size_t printer_tools =
        selected_project()
            .config_containers()
            .front()
            ->selected_preset()
            .hw_config.material_slot_count();
    REQUIRE(printer_tools < 15);
    const auto painting_infos = std::count_if(
        dialogs.infos.begin(),
        dialogs.infos.end(),
        [](const std::string& text) { return text.starts_with("The painting of"); }
    );
    CAPTURE(dialogs.infos);
    if (above_printer) {
        REQUIRE(painting_infos == 1);
        const std::string expected = fmt::format(
            "The painting of painted.3mf uses material slot 15, but the printer has only {} "
            "material {}. Areas painted with a missing slot are printed with the material of "
            "their part. Select a printer with at least 15 material slots to print them as "
            "painted.",
            printer_tools,
            printer_tools == 1 ? "slot" : "slots"
        );
        CHECK(
            *std::find_if(
                dialogs.infos.begin(),
                dialogs.infos.end(),
                [](const std::string& text) { return text.starts_with("The painting of"); }
            )
            == expected
        );
    } else {
        CHECK(painting_infos == 0);
    }
    // The painting is loaded, the user is not told that only the geometry was.
    if (!as_geometry) {
        CHECK(
            std::count(
                dialogs.infos.begin(),
                dialogs.infos.end(),
                "The 3MF file does not contain PrusaSlicer configuration. Only geometry and its "
                "painting were loaded."
            )
            == 1
        );
    }
    CHECK(
        std::count_if(
            dialogs.infos.begin(),
            dialogs.infos.end(),
            [](const std::string& text) { return text.ends_with("Only geometry was loaded."); }
        )
        == 0
    );
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "The painting of a 3MF imported onto a bed is told about with the printer of the bed",
    "[FileOpen][GeometryOnly3mf][Painting]"
)
{
    // The test bundle has printer presets of single-tool printers only, the printer of the bed
    // differs from the default one by its virtual extruders.
    Slic3r::Domain::ConfigContainer& cc = *selected_project().config_containers().front();
    const std::size_t printer_tools     = cc.selected_preset().hw_config.material_slot_count();
    REQUIRE(printer_tools < 14);
    const unsigned int virtual_extruder = GENERATE(0u, 15u, 16u);
    CAPTURE(printer_tools, virtual_extruder);
    if (virtual_extruder != 0) {
        cc.virtual_extruders().push_back(Slic3r::Domain::VirtualExtruder{.id = virtual_extruder});
    }

    // "CC" is tool 15.
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "painted.3mf",
        {{Vec3d{0., 0., 0.}, Vec3d{20., 20., 20.}}},
        1,
        {"paint_color=\"CC\""}
    );
    AnsweringDialogProvider dialogs{false};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, true);
    project_interactor->set_dialog_provider(nullptr);

    CAPTURE(dialogs.infos);
    std::vector<std::string> painting_infos;
    std::copy_if(
        dialogs.infos.begin(),
        dialogs.infos.end(),
        std::back_inserter(painting_infos),
        [](const std::string& text) { return text.starts_with("The painting of"); }
    );
    const std::string printer = fmt::format(
        "The painting of painted.3mf uses material slot 15, but the printer has only {} material "
        "{}. ",
        printer_tools,
        printer_tools == 1 ? "slot" : "slots"
    );
    const std::string select =
        " Select a printer with at least 15 material slots to print them as painted.";
    if (virtual_extruder == 0) {
        // Tool 15 is above the printer, its areas print with the material of their part.
        REQUIRE(painting_infos.size() == 1);
        CHECK(
            painting_infos.front()
            == printer
                + "Areas painted with a missing slot are printed with the material of their part."
                + select
        );
    } else if (virtual_extruder == 15) {
        // Tool 15 is a virtual extruder of the printer of the bed.
        CHECK(painting_infos.empty());
    } else {
        // Tool 15 is between the material slots and virtual extruder 16.
        REQUIRE(painting_infos.size() == 1);
        CHECK(
            painting_infos.front()
            == printer + "Areas painted with a missing slot are not printed as painted." + select
        );
    }
}

TEST_CASE_METHOD(
    GeometryOnly3mfFixture,
    "The painting of a 3MF with configuration is not told about",
    "[FileOpen][GeometryOnly3mf][Painting]"
)
{
    // A painting with tool 15, saved by this version into a project of a single-tool printer.
    const fs::path painted = write_geometry_only_3mf(
        temp.path() / "painted.3mf",
        {{Vec3d{0., 0., 0.}, Vec3d{20., 20., 20.}}},
        1,
        {"paint_color=\"CC\""}
    );
    open(painted, false);
    REQUIRE(selected_project().model().objects.size() == 1);
    const fs::path file = temp.path() / "project.3mf";
    REQUIRE(
        project_interactor->save_project(project_interactor->selected_project_id(), file, {}).saved
    );

    const bool as_geometry = GENERATE(false, true);
    CAPTURE(as_geometry);
    project_interactor->new_project();
    AnsweringDialogProvider dialogs{false};
    project_interactor->set_dialog_provider(&dialogs);
    open(file, as_geometry);
    project_interactor->set_dialog_provider(nullptr);

    CAPTURE(dialogs.infos);
    REQUIRE(selected_project().model().objects.size() == 1);
    const Slic3r::Domain::ModelObject& object = *selected_project().model().objects.front();
    REQUIRE(object.volumes.size() == 1);
    CHECK(object.volumes.front()->mm_segmentation_facets.get_triangle_as_string(0) == "CC");
    CHECK(
        std::none_of(
            dialogs.infos.begin(),
            dialogs.infos.end(),
            [](const std::string& text)
            {
                return text.starts_with("The painting of")
                    || text.find("Only geometry") != std::string::npos;
            }
        )
    );
}
