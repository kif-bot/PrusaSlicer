#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/FileOpen/ArchiveTestUtils.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Biz/Scene/Selection.hpp"
#include "Slic3r/Biz/VolumeReloadLogic.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/ScopedThreadDispatcher.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include <boost/filesystem/operations.hpp>
#include <fmt/format.h>

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using Slic3r::App::Plater::ThumbnailImageGenerator;
using Slic3r::App::Platform::StdMainThreadDispatcher;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::Preset::IO::BundlePaths;
using Slic3r::Biz::Scene::ObjectSelection;
using Slic3r::Biz::Scene::SceneInteractor;
using Slic3r::Biz::Scene::SelectionMode;
using Slic3r::Biz::VolumeReloadLogic::ReloadFromDiskResult;
using Slic3r::Domain::ElementRefs;
using Slic3r::Domain::ModelObject;
using Slic3r::Domain::ModelVolume;
using Slic3r::Domain::TriangleMesh;
using Slic3r::Domain::Vec3d;
using Slic3r::Domain::Vec3f;
using Slic3r::Domain::Workbench;

using Slic3r::set_data_dir;
using Slic3r::Biz::store_stl;
using Slic3r::Biz::Algorithms::BoundingBox::sizes;
using Slic3r::Biz::Algorithms::TriangleMesh::make_cube;
using Slic3r::Biz::VolumeReloadLogic::reload_selection;

namespace fs = boost::filesystem;

struct VolumeReloadLogicFixture
{
    VolumeReloadLogicFixture()
    {
        set_data_dir(Tests::get_datadir().string());

        project_interactor.preset_interactor().load_preset_bundle(
            BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor.new_project();
    }

    ~VolumeReloadLogicFixture()
    {
        fs::remove(source_file_path);
        fs::remove(source_3mf_path);
    }

    /**
     * @brief Writes a 3MF without any PrusaSlicer data, as CAD programs write it: one object
     * named "Body1" which is a cube with the given side at the origin.
     */
    void write_geometry_only_3mf(double side) const
    {
        write_geometry_only_3mf(std::vector{side});
    }

    /**
     * @brief Writes a 3MF without any PrusaSlicer data with one object per side, all named
     * "Body1": cubes with the given sides at the origin.
     */
    void write_geometry_only_3mf(const std::vector<double>& sides) const
    {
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
        std::string objects;
        std::string items;
        for (std::size_t object_idx = 0; object_idx < sides.size(); ++object_idx) {
            const double side = sides[object_idx];
            std::string vertices;
            for (int i = 0; i < 8; ++i) {
                vertices += fmt::format(
                    "<vertex x=\"{}\" y=\"{}\" z=\"{}\"/>",
                    (i & 1) ? side : 0.,
                    (i & 2) ? side : 0.,
                    (i & 4) ? side : 0.
                );
            }
            objects += fmt::format(
                "<object id=\"{}\" name=\"Body1\" type=\"model\"><mesh><vertices>{}</vertices>"
                "<triangles>{}</triangles></mesh></object>",
                object_idx + 1,
                vertices,
                triangles
            );
            items += fmt::format("<item objectid=\"{}\"/>", object_idx + 1);
        }
        const std::string model =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<model xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
            "unit=\"millimeter\" xml:lang=\"en-US\"><resources>"
            + objects
            + "</resources><build>"
            + items
            + "</build></model>";
        const std::string content_types =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
            "<Default Extension=\"rels\" "
            "ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"model\" "
            "ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>"
            "</Types>";
        const std::string rels =
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" "
            "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/></Relationships>";
        fs::remove(source_3mf_path);
        Slic3r::Biz::FileOpen::Tests::write_zip(
            source_3mf_path,
            {{"[Content_Types].xml", content_types},
             {"_rels/.rels", rels},
             {"3D/3dmodel.model", model}}
        );
    }

    void select(const ElementRefs& instances)
    {
        scene_interactor.set_object_selection(ObjectSelection{SelectionMode::Instance, instances});
    }

    ReloadFromDiskResult reload()
    {
        return reload_selection(
            [](const fs::path&) -> std::optional<fs::path> { return std::nullopt; },
            scene_interactor,
            nullptr
        );
    }

    const ModelVolume& first_volume(const ElementRefs& instances) const
    {
        const ModelObject* object =
            project_interactor.selected_project().find_object_by_id(instances.front().object_id);
        REQUIRE(object != nullptr);
        return *object->volumes.front();
    }

    Workbench workbench;

    StdMainThreadDispatcher dispatcher;
    Tests::AppInstanceMessageHandlerScope app_instance_message_handler_scope{dispatcher};
    Tests::JobManagerScope job_manager_scope{dispatcher};
    ThumbnailImageGenerator thumbnail_image_generator;
    ProjectInteractor project_interactor{workbench, dispatcher, thumbnail_image_generator};
    SceneInteractor& scene_interactor{project_interactor.scene_interactor()};
    Tests::ScopedThreadDispatcher thread_dispatcher{dispatcher};

    fs::path source_file_path{fs::temp_directory_path() / fs::unique_path("%%%%-%%%%-%%%%.stl")};
    fs::path source_3mf_path{fs::temp_directory_path() / fs::unique_path("%%%%-%%%%-%%%%.3mf")};
};

TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "Reload from disk applies the unit conversion of the original import",
    "[VolumeReloadLogic]"
)
{
    ModelVolume::Source
        volume_source{.input_file = source_file_path.string(), .object_idx = 0, .volume_idx = 0};
    double millimeters_per_source_unit = 1.;

    SECTION("meters")
    {
        volume_source.is_converted_from_meters = true;
        millimeters_per_source_unit            = 1000.;
    }

    SECTION("inches")
    {
        volume_source.is_converted_from_inches = true;
        millimeters_per_source_unit            = 25.4;
    }

    const double cube_side_in_source_units = 0.05;
    const TriangleMesh source_mesh{
        make_cube(cube_side_in_source_units, cube_side_in_source_units, cube_side_in_source_units)
    };

    REQUIRE(store_stl(source_file_path.string(), source_mesh, true));

    TriangleMesh imported_mesh = source_mesh;
    imported_mesh.scale(static_cast<float>(millimeters_per_source_unit) * Vec3f::Ones());

    const ElementRefs instances = scene_interactor.new_object_from_mesh(
        std::move(imported_mesh),
        source_file_path.filename().string(),
        volume_source
    );
    REQUIRE(instances.size() == 1);

    const ReloadFromDiskResult result = reload_selection(
        [](const fs::path&) -> std::optional<fs::path> { return std::nullopt; },
        scene_interactor,
        nullptr
    );
    REQUIRE(result.failed_volume_names.empty());
    REQUIRE(result.changed_volume_count == 1);

    const ModelObject* object =
        project_interactor.selected_project().find_object_by_id(instances.front().object_id);
    REQUIRE(object != nullptr);

    const ModelVolume& reloaded_volume = *object->volumes.front();
    const Vec3d reloaded_size          = sizes(reloaded_volume.mesh().bounding_box());
    CHECK(
        reloaded_size.x() == Catch::Approx(cube_side_in_source_units * millimeters_per_source_unit)
    );
    CHECK(
        reloaded_volume.source.is_converted_from_meters == volume_source.is_converted_from_meters
    );
    CHECK(
        reloaded_volume.source.is_converted_from_inches == volume_source.is_converted_from_inches
    );
}

// prusa3d/PrusaSlicer#16261: reload from disk worked only once, the reloaded volume lost its source
// file when the file was a 3MF.
TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "A volume reloaded from a 3MF can be reloaded again",
    "[VolumeReloadLogic]"
)
{
    write_geometry_only_3mf(10.);
    // A volume of a project whose source is a 3MF.
    const ModelVolume::Source
        volume_source{.input_file = source_3mf_path.string(), .object_idx = 0, .volume_idx = 0};
    const ElementRefs instances =
        scene_interactor.new_object_from_mesh(make_cube(10., 10., 10.), "Body1", volume_source);
    REQUIRE(instances.size() == 1);

    select(instances);
    const ReloadFromDiskResult first_result = reload();
    REQUIRE(first_result.failed_volume_names.empty());
    REQUIRE(first_result.changed_volume_count == 1);
    CHECK(first_volume(instances).source.input_file == source_3mf_path.string());

    select(instances);
    REQUIRE(scene_interactor.can_reload_selection_from_disk());

    write_geometry_only_3mf(20.);
    const ReloadFromDiskResult second_result = reload();
    REQUIRE(second_result.failed_volume_names.empty());
    REQUIRE(second_result.changed_volume_count == 1);
    CHECK(sizes(first_volume(instances).mesh().bounding_box()).x() == Catch::Approx(20.));
}

// A 3MF without PrusaSlicer data names no source for its volumes, they come from the 3MF itself.
TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "A volume imported from a 3MF without configuration can be reloaded from disk",
    "[VolumeReloadLogic]"
)
{
    write_geometry_only_3mf(10.);
    std::vector<Slic3r::Biz::FileLoadingLogic::ImportedFileData> data{
        Slic3r::Biz::FileLoadingLogic::read_files_for_import({source_3mf_path}, 1, nullptr, nullptr)
    };
    REQUIRE(data.size() == 1);
    const ElementRefs instances =
        Slic3r::Biz::FileLoadingLogic::add_imported_files_to_scene(
            std::move(data),
            scene_interactor,
            Slic3r::Domain::Vec2d::Zero()
        )
            .instances;
    REQUIRE(instances.size() == 1);
    CHECK(first_volume(instances).source.input_file == source_3mf_path.string());

    select(instances);
    REQUIRE(scene_interactor.can_reload_selection_from_disk());

    write_geometry_only_3mf(20.);
    const ReloadFromDiskResult result = reload();
    REQUIRE(result.failed_volume_names.empty());
    REQUIRE(result.changed_volume_count == 1);
    CHECK(sizes(first_volume(instances).mesh().bounding_box()).x() == Catch::Approx(20.));
}

// Only the volumes which name no source get one: the sources a PrusaSlicer project stores are kept,
// and opening a project does not fill any source.
TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "The volume sources stored in a project 3MF are kept",
    "[VolumeReloadLogic]"
)
{
    const ModelVolume::Source
        stored_source{.input_file = source_file_path.string(), .object_idx = 2, .volume_idx = 1};
    scene_interactor.new_object_from_mesh(make_cube(10., 10., 10.), "Sourced", stored_source);
    scene_interactor.new_object_from_mesh(make_cube(10., 10., 10.), "Unsourced");
    Slic3r::store_3mf(source_3mf_path.string(), project_interactor.selected_project());

    const auto find_volume =
        [](const Slic3r::Domain::Model& model, const std::string& name) -> const ModelVolume&
    {
        for (const ModelObject* object : model.objects) {
            if (object->name == name) {
                REQUIRE(object->volumes.size() == 1);
                return *object->volumes.front();
            }
        }
        FAIL("No object " << name);
        throw std::logic_error("unreachable");
    };
    const auto check_stored_source = [&](const ModelVolume::Source& source)
    {
        CHECK(source.input_file == stored_source.input_file);
        CHECK(source.object_idx == stored_source.object_idx);
        CHECK(source.volume_idx == stored_source.volume_idx);
    };

    SECTION("opened as a project")
    {
        const Slic3r::Domain::Preset::Bundle bundle = Slic3r::Biz::Preset::IO::load_bundle(
            BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        const Slic3r::Domain::Project project =
            Slic3r::Biz::FileLoadingLogic::load_file_as_project(source_3mf_path, bundle, nullptr);

        check_stored_source(find_volume(project.model(), "Sourced").source);
        const ModelVolume::Source& unsourced = find_volume(project.model(), "Unsourced").source;
        CHECK(unsourced.input_file.empty());
        CHECK(unsourced.object_idx == -1);
        CHECK(unsourced.volume_idx == -1);
    }

    std::vector<Slic3r::Biz::FileLoadingLogic::ImportedFileData> data{
        Slic3r::Biz::FileLoadingLogic::read_files_for_import({source_3mf_path}, 1, nullptr, nullptr)
    };
    REQUIRE(data.size() == 1);
    REQUIRE(data.front().model.has_value());
    const Slic3r::Domain::Model& imported = *data.front().model;

    SECTION("imported as geometry, a volume with a stored source keeps it")
    {
        check_stored_source(find_volume(imported, "Sourced").source);
    }

    SECTION("imported as geometry, a volume without a stored source comes from the project")
    {
        const ModelVolume::Source& unsourced = find_volume(imported, "Unsourced").source;
        CHECK(unsourced.input_file == source_3mf_path.string());
        CHECK(unsourced.object_idx >= 0);
        CHECK(unsourced.volume_idx == 0);
    }
}

// The usual way to open a single 3MF is as a project. Without PrusaSlicer configuration its
// geometry comes from the 3MF, so it can be reloaded from it.
TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "A volume of a 3MF without configuration opened as a project can be reloaded from disk",
    "[VolumeReloadLogic]"
)
{
    // A first object with zero volume is removed when loading, the cube is the first object then.
    write_geometry_only_3mf(std::vector{0.0001, 10.});
    const Slic3r::Domain::Preset::Bundle bundle =
        Slic3r::Biz::Preset::IO::load_bundle(BundlePaths::make_test_runtime(Tests::get_datadir()));
    const Slic3r::Domain::Project project =
        Slic3r::Biz::FileLoadingLogic::load_file_as_project(source_3mf_path, bundle, nullptr);

    REQUIRE(project.model().objects.size() == 1);
    REQUIRE(project.model().objects.front()->volumes.size() == 1);
    const ModelVolume& volume = *project.model().objects.front()->volumes.front();
    CHECK(volume.source.input_file == source_3mf_path.string());
    CHECK(volume.source.object_idx == 0);
    CHECK(volume.source.volume_idx == 0);
    CHECK(Slic3r::Biz::Algorithms::ModelVolume::is_reloadable_from_disk(volume));
}

// The volume of a project whose own volumes store their sources (files on the machine that
// saved the project) is reloaded from the project, and keeps the project as its source.
TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "A volume reloaded from a project 3MF keeps the project as its source",
    "[VolumeReloadLogic]"
)
{
    const ModelVolume::Source
        inner_source{.input_file = source_file_path.string(), .object_idx = 0, .volume_idx = 0};
    scene_interactor.new_object_from_mesh(make_cube(10., 10., 10.), "Sourced", inner_source);
    Slic3r::store_3mf(source_3mf_path.string(), project_interactor.selected_project());

    const ModelVolume::Source
        project_source{.input_file = source_3mf_path.string(), .object_idx = 0, .volume_idx = 0};
    const ElementRefs instances =
        scene_interactor.new_object_from_mesh(make_cube(20., 20., 20.), "Sourced", project_source);
    REQUIRE(instances.size() == 1);

    select(instances);
    const ReloadFromDiskResult result = reload();
    REQUIRE(result.failed_volume_names.empty());
    REQUIRE(result.changed_volume_count == 1);
    CHECK(sizes(first_volume(instances).mesh().bounding_box()).x() == Catch::Approx(10.));
    CHECK(first_volume(instances).source.input_file == source_3mf_path.string());

    select(instances);
    CHECK(scene_interactor.can_reload_selection_from_disk());
}

// The source indices are those of the model a reload reads, in which objects with zero volume
// are removed. Otherwise a reload falls back to the name and may take the wrong object.
TEST_CASE_METHOD(
    VolumeReloadLogicFixture,
    "A 3MF with an object of zero volume reloads the right object",
    "[VolumeReloadLogic]"
)
{
    write_geometry_only_3mf(std::vector{0.0001, 10., 20.});
    std::vector<Slic3r::Biz::FileLoadingLogic::ImportedFileData> data{
        Slic3r::Biz::FileLoadingLogic::read_files_for_import({source_3mf_path}, 1, nullptr, nullptr)
    };
    REQUIRE(data.size() == 1);
    const ElementRefs instances =
        Slic3r::Biz::FileLoadingLogic::add_imported_files_to_scene(
            std::move(data),
            scene_interactor,
            Slic3r::Domain::Vec2d::Zero()
        )
            .instances;
    REQUIRE(instances.size() == 2);

    // The instance of the 20 mm cube.
    std::optional<ElementRefs> larger;
    for (const Slic3r::Domain::ElementRef& instance : instances) {
        if (sizes(first_volume({instance}).mesh().bounding_box()).x() > 15.) {
            larger = ElementRefs{instance};
        }
    }
    REQUIRE(larger.has_value());
    CHECK(first_volume(*larger).source.object_idx == 1);

    write_geometry_only_3mf(std::vector{0.0001, 10., 25.});
    select(*larger);
    const ReloadFromDiskResult result = reload();
    REQUIRE(result.failed_volume_names.empty());
    REQUIRE(result.changed_volume_count == 1);
    CHECK(sizes(first_volume(*larger).mesh().bounding_box()).x() == Catch::Approx(25.));
}
