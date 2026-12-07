#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/FileOpen/FileOpeningInteractor.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/BedInstance.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include "ArchiveTestUtils.hpp"

#include <boost/nowide/filesystem.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <chrono>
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
 */
std::string box_object(int id, const std::string& name, const Vec3d& min, const Vec3d& size)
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
    for (const auto& face : faces) {
        triangles +=
            fmt::format("<triangle v1=\"{}\" v2=\"{}\" v3=\"{}\"/>", face[0], face[1], face[2]);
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
 */
fs::path
write_geometry_only_3mf(const fs::path& file, const std::vector<std::pair<Vec3d, Vec3d>>& boxes)
{
    std::string objects;
    std::string items;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        objects +=
            box_object(int(i) + 1, "Body" + std::to_string(i + 1), boxes[i].first, boxes[i].second);
        items += fmt::format("<item objectid=\"{}\"/>", i + 1);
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

    void show_info_dialog(const std::string&, const std::string&, bool) override {}

    void show_warning_dialog(const std::string&, const std::string&) override {}

    void show_error_dialog(const std::string&, const std::string&) override {}

    std::optional<Slic3r::Biz::StepLoadDialogResult>
    show_load_step_dialog(const std::string&, double, double, bool) override
    {
        return std::nullopt;
    }

    bool answer;
    std::vector<std::string> titles;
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
        ::Tests::dispatch_until(dispatcher, [] { return false; }, std::chrono::milliseconds(200));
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
    // Three bodies of one assembly, stacked on each other, as in a CAD export.
    const fs::path file = write_geometry_only_3mf(
        temp.path() / "stack.3mf",
        {{Vec3d{-12.5, -12.5, 0.}, Vec3d{25., 25., 25.}},
         {Vec3d{-12.5, -12.5, 25.}, Vec3d{25., 25., 25.}},
         {Vec3d{-12.5, -12.5, 50.}, Vec3d{25., 25., 25.}}}
    );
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
