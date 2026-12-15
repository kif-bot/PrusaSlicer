#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Project.hpp"
#include "Slic3r/Biz/Config/3mf_legacy.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"
#include "Slic3r/Biz/Format/ProjectFileConstants.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/ScopedFileSizeLimit.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <optional>

#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <regex>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

using namespace Slic3r;
using namespace Slic3r::Biz;

namespace fs = boost::filesystem;

using Slic3r::Domain::FacetsAnnotation;
using Slic3r::Domain::ModelObjectPtrs;
using Slic3r::Domain::ModelVolume;
using Slic3r::Domain::Project;
using Slic3r::Domain::Vec3d;
using Slic3r::Domain::TriangleSelector::TriangleStateType;

namespace {

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

size_t entry_count(const fs::path& dir)
{
    return static_cast<size_t>(
        std::distance(fs::directory_iterator(dir), fs::directory_iterator())
    );
}

} // namespace

static inline std::string test_3mf_path(const char* path)
{
    return std::string(TEST_DATA_DIR) + "/test_3mf/" + path;
}

TEST_CASE("3MF production extension - component without p:path resolves within same file", "[3mf]")
{
    // 3MF Production Extension allows geometry in sub-model files.
    // Per spec (Chapter 2): "Only a component element in the root model file MAY contain a path
    // attribute" and "Non-root model file components MUST only reference objects in the same
    // model file." So components in sub-models reference local objects via objectid alone,
    // without p:path. The parser must resolve such local references correctly.
    const Loaded3MF loaded         = load_3mf(test_3mf_path("production_ext.3mf"));
    const ModelObjectPtrs& objects = loaded.model.objects;

    // Must produce exactly 1 object (not 2 - no ghost empty object, no extra nonprintable object)
    REQUIRE(objects.size() == 1);

    // The single object must have geometry (1 volume of type MODEL_PART)
    REQUIRE(objects[0]->volumes.size() == 1);
    CHECK(objects[0]->volumes[0]->is_model_part());

    // The object must have 1 instance with the build item transform (translation 50,50,0)
    REQUIRE(objects[0]->instances.size() == 1);
    Vec3d offset = objects[0]->instances[0]->get_offset();
    CHECK(Domain::is_approx(offset.x(), 50.0));
    CHECK(Domain::is_approx(offset.y(), 50.0));

    // The mesh must have actual geometry (8 vertices, 12 triangles of a 10x10x10 cube)
    CHECK(objects[0]->volumes[0]->mesh().its.vertices.size() == 8);
    CHECK(objects[0]->volumes[0]->mesh().its.indices.size() == 12);
}

namespace {

constexpr size_t STATE_TYPE_NONE = static_cast<size_t>(TriangleStateType::NONE);

void paint_facets(
    ModelVolume& volume,
    FacetsAnnotation ModelVolume::* facets_member,
    const int painted_facets_count,
    const TriangleStateType state
)
{
    Algorithms::TriangleSelector selector{volume.mesh()};
    for (int facet_idx = 0; facet_idx < painted_facets_count; ++facet_idx) {
        selector.set_facet(facet_idx, state);
    }

    (volume.*facets_member).triangle_splitting_data = selector.serialize();
}

} // namespace

TEST_CASE("3MF round trip restores used_states of painted volumes - NONE", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(3, 3);

    ModelVolume* partially_painted_volume = project.model().objects[0]->volumes.front();
    ModelVolume* fully_painted_volume     = project.model().objects[1]->volumes.front();
    ModelVolume* seam_painted_volume      = project.model().objects[2]->volumes.front();

    const int facets_count = static_cast<int>(partially_painted_volume->mesh().facets_count());

    paint_facets(
        *partially_painted_volume,
        &ModelVolume::mm_segmentation_facets,
        facets_count - 1,
        TriangleStateType::Extruder2
    );

    paint_facets(
        *fully_painted_volume,
        &ModelVolume::mm_segmentation_facets,
        facets_count,
        TriangleStateType::Extruder2
    );

    paint_facets(*seam_painted_volume, &ModelVolume::seam_facets, 1, TriangleStateType::ENFORCER);

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-3mf-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "painted_round_trip.3mf";
    store_3mf(file_path.string(), project);

    const Loaded3MF loaded = load_3mf(file_path.string());
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(loaded.model.objects.size() == 3);
    REQUIRE(loaded.model.objects[0]->volumes.size() == 1);
    REQUIRE(loaded.model.objects[1]->volumes.size() == 1);
    REQUIRE(loaded.model.objects[2]->volumes.size() == 1);

    const ModelVolume& loaded_partially_painted = *loaded.model.objects[0]->volumes.front();
    const ModelVolume& loaded_fully_painted     = *loaded.model.objects[1]->volumes.front();
    const ModelVolume& loaded_seam_painted      = *loaded.model.objects[2]->volumes.front();

    // Partially painted: one facet has no serialized record, so NONE must be marked as used.
    CHECK(loaded_partially_painted.mm_segmentation_facets.get_data().used_states[STATE_TYPE_NONE]);
    CHECK_FALSE(loaded_partially_painted.is_fully_mm_painted());

    // Fully painted: every facet has a serialized record, so NONE must stay unused.
    CHECK_FALSE(
        loaded_fully_painted.mm_segmentation_facets.get_data().used_states[STATE_TYPE_NONE]
    );
    CHECK(loaded_fully_painted.is_fully_mm_painted());

    CHECK_FALSE(loaded_seam_painted.seam_facets.empty());
    CHECK(loaded_seam_painted.seam_facets.get_data().used_states[STATE_TYPE_NONE]);
}

namespace {

// Loads a 3mf written by the current (core-spec) writer using the legacy 2.x importer, which
// only understands MM segmentation stored inline as slic3rpe:mmu_segmentation <triangle>
// attributes - never Metadata/Slic3r_facets_annotation.json.
Domain::Model load_with_legacy_importer(const fs::path& file_path)
{
    Domain::Model legacy_model;
    Domain::ConfigPack cfg;
    Biz::LegacyPresetMetadata preset_metadata;
    boost::optional<Slic3r::Semver> generator_version;
    Domain::WipeTowersOnBeds wipe_towers;
    Domain::CustomGCodesOnBeds custom_gcodes;
    Biz::VirtualExtrudersConfig virtual_extruders_config;

    bool loaded_ok = Slic3rLegacy::load_3mf_legacy(
        file_path.string().c_str(),
        cfg,
        preset_metadata,
        &legacy_model,
        true,
        generator_version,
        wipe_towers,
        custom_gcodes,
        virtual_extruders_config
    );
    REQUIRE(loaded_ok);
    return legacy_model;
}

} // namespace

TEST_CASE("3MF dual-write: version-1 MM segmentation is readable by the legacy 2.x importer", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);

    ModelVolume* volume = project.model().objects[0]->volumes.front();
    const int facets_count = static_cast<int>(volume->mesh().facets_count());
    // Extruder16 (value 16) is the highest state that still fits version 1 encoding.
    paint_facets(*volume, &ModelVolume::mm_segmentation_facets, facets_count, TriangleStateType::Extruder16);

    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-3mf-dualwrite-v1-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "dual_write_v1.3mf";
    store_3mf(file_path.string(), project);

    const Domain::Model legacy_model = load_with_legacy_importer(file_path);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(legacy_model.objects.size() == 1);
    REQUIRE(legacy_model.objects[0]->volumes.size() == 1);

    const ModelVolume& legacy_volume = *legacy_model.objects[0]->volumes.front();
    REQUIRE_FALSE(legacy_volume.mm_segmentation_facets.empty());
    for (int i = 0; i < facets_count; ++i) {
        CHECK(
            legacy_volume.mm_segmentation_facets.get_triangle_as_string(i) ==
            volume->mm_segmentation_facets.get_triangle_as_string(i)
        );
    }
}

TEST_CASE("3MF dual-write: version-2 MM segmentation is not dual-written for the legacy importer", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);

    ModelVolume* volume = project.model().objects[0]->volumes.front();
    const int facets_count = static_cast<int>(volume->mesh().facets_count());
    // Any state beyond the named Extruder1..16 enumerators (17-255) forces version 2 encoding,
    // which the legacy inline attribute can't represent - a 2.x reader can't decode it anyway.
    paint_facets(*volume, &ModelVolume::mm_segmentation_facets, facets_count, static_cast<TriangleStateType>(20));

    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-3mf-dualwrite-v2-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "dual_write_v2.3mf";
    store_3mf(file_path.string(), project);

    const Domain::Model legacy_model = load_with_legacy_importer(file_path);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(legacy_model.objects.size() == 1);
    REQUIRE(legacy_model.objects[0]->volumes.size() == 1);

    // A 2.x reader only ever sees MM painting via the inline attribute, so when it's skipped
    // (version 2 data can't be dual-written) the legacy importer must find no MM painting at all.
    CHECK(legacy_model.objects[0]->volumes.front()->mm_segmentation_facets.empty());
}

TEST_CASE("3MF round trip restores the per-object settings of both technologies", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);

    Domain::ModelObject& object = *project.model().objects.front();
    object.object_settings.overrides.set("fill_density", Domain::Percentage{42.});
    object.object_settings_sla.overrides.set("pad_enable", false);
    object.object_settings_sla.overrides.set("support_object_elevation", 7.5);

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-3mf-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "object_settings_round_trip.3mf";
    store_3mf(file_path.string(), project);

    const Loaded3MF loaded = load_3mf(file_path.string());
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(loaded.model.objects.size() == 1);
    const Domain::ModelObject& loaded_object = *loaded.model.objects.front();

    const std::optional<Domain::ConfigItem> fill_density{
        loaded_object.object_settings.overrides.get("fill_density")};
    REQUIRE(fill_density);
    CHECK(fill_density->get<Domain::Percentage>() == Domain::Percentage{42.});

    CHECK(loaded_object.object_settings_sla.overrides.size() == 2);
    const std::optional<Domain::ConfigItem> pad_enable{
        loaded_object.object_settings_sla.overrides.get("pad_enable")};
    REQUIRE(pad_enable);
    CHECK_FALSE(pad_enable->get<bool>());
    const std::optional<Domain::ConfigItem> elevation{
        loaded_object.object_settings_sla.overrides.get("support_object_elevation")};
    REQUIRE(elevation);
    CHECK(elevation->get<double>() == 7.5);
}

TEST_CASE("3MF round trip keeps a solid infill angle that is not set and one that is", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);

    Domain::ModelObject& object = *project.model().objects.front();
    REQUIRE(!object.volumes.empty());
    // The object overrides the angle with "not set", its volume with 60 degrees.
    object.object_settings.overrides.set("solid_fill_angle", std::optional<int>{});
    object.volumes.front()->volume_settings.overrides.set("solid_fill_angle", std::optional<int>{60});

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-3mf-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "solid_fill_angle_round_trip.3mf";
    store_3mf(file_path.string(), project);

    // The setting is stored only in the project file of this version, which 2.x does not read. The value
    // that is not set is stored as null, never as an empty value that would read as something else.
    std::vector<std::string> stored;
    {
        Algorithms::ZipArchive archive =
            Algorithms::ZipArchive::open(file_path.string(), Algorithms::ZipArchive::Mode::Read);
        REQUIRE(archive.is_open());
        for (int index = 0; index < archive.get_num_files(); ++index) {
            mz_zip_archive_file_stat stat;
            REQUIRE(archive.stat_file(index, stat));
            std::string data(stat.m_uncomp_size, '\0');
            REQUIRE(archive.extract_entry_to(index, data.data(), data.size()));
            for (size_t pos = data.find("solid_fill_angle"); pos != std::string::npos;
                 pos = data.find("solid_fill_angle", pos + 1)) {
                CHECK(std::string(stat.m_filename) == Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH);
                stored.push_back(data.substr(pos, 60));
            }
        }
    }
    REQUIRE(stored.size() >= 2);
    for (const std::string& text : stored) {
        CAPTURE(text);
        CHECK_FALSE(std::regex_search(text, std::regex{R"(^solid_fill_angle\W*("\s*"|=\s*($|\n)|value="\s*"))"}));
    }
    const auto stored_as = [&stored](const std::string& value) {
        return std::any_of(stored.begin(), stored.end(), [&value](const std::string& text) {
            return std::regex_search(text, std::regex{"^solid_fill_angle\":\\s*" + value + "\\b"});
        });
    };
    CHECK(stored_as("null"));
    CHECK(stored_as("60"));

    const Loaded3MF loaded = load_3mf(file_path.string());
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(loaded.model.objects.size() == 1);
    const Domain::ModelObject& loaded_object = *loaded.model.objects.front();
    const std::optional<Domain::ConfigItem> object_angle{
        loaded_object.object_settings.overrides.get("solid_fill_angle")};
    REQUIRE(object_angle);
    CHECK_FALSE(object_angle->get<std::optional<int>>().has_value());

    REQUIRE(!loaded_object.volumes.empty());
    const std::optional<Domain::ConfigItem> volume_angle{
        loaded_object.volumes.front()->volume_settings.overrides.get("solid_fill_angle")};
    REQUIRE(volume_angle);
    CHECK(volume_angle->get<std::optional<int>>() == std::optional<int>{60});
}

TEST_CASE("3MF round trip keeps support points user modified", "[3mf]")
{
    using Domain::SLA::DrainHole;
    using Domain::SLA::PointsStatus;
    using Domain::SLA::SupportPoint;
    using Domain::SLA::SupportPointType;
    using Domain::Vec3f;

    Project project;
    project.model() = Test::generate_cubes(2, 2);

    // Only the first object has (user modified) points, the second one has generated points.
    // The first object has a second, transformed part with its own point and drain hole.
    Domain::ModelObject& edited = *project.model().objects.front();
    Domain::ModelVolume& part = *Algorithms::ModelObject::add_volume(&edited, edited.volumes.front()->mesh());
    part.set_scaling_factor(Vec3d{2., 2., 2.});
    part.set_offset(Vec3d{30., 0., 0.});
    edited.volumes.front()->sla_support_points = {
        SupportPoint{Vec3f{10.f, 10.f, 0.f}, 0.2f, SupportPointType::island},
        SupportPoint{Vec3f{0.f, 10.f, 10.f}, 0.3f, SupportPointType::manual_add},
    };
    part.sla_support_points = {SupportPoint{Vec3f{1.f, 2.f, 3.f}, 0.4f}};
    part.sla_drain_holes    = {DrainHole{Vec3f{4.f, 5.f, 6.f}, Vec3f{0.f, 1.f, 0.f}, 1.5f, 3.f}};
    edited.sla_points_status = PointsStatus::UserModified;
    project.model().objects.back()->sla_points_status = PointsStatus::AutoGenerated;

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-3mf-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "support_points_round_trip.3mf";
    store_3mf(file_path.string(), project);

    const Loaded3MF loaded = load_3mf(file_path.string());
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(loaded.model.objects.size() == 2);
    const Domain::ModelObject& loaded_edited = *loaded.model.objects.front();
    CHECK(loaded_edited.sla_points_status == PointsStatus::UserModified);
    REQUIRE(loaded_edited.volumes.size() == 2);
    const ModelVolume& loaded_first = *loaded_edited.volumes.front();
    REQUIRE(loaded_first.sla_support_points.size() == 2);
    CHECK(loaded_first.sla_support_points[0].is_island());
    CHECK(loaded_first.sla_support_points[1].head_front_radius == 0.3f);
    CHECK(loaded_first.sla_drain_holes.empty());
    // Stored per volume, in its mesh coordinates.
    const ModelVolume& loaded_part = *loaded_edited.volumes.back();
    CHECK(loaded_part.sla_support_points == part.sla_support_points);
    CHECK(loaded_part.sla_drain_holes == part.sla_drain_holes);

    const Domain::ModelObject& loaded_generated = *loaded.model.objects.back();
    CHECK(loaded_generated.sla_points_status == PointsStatus::NoPoints);
    CHECK(loaded_generated.volumes.front()->sla_support_points.empty());
}

namespace {

// Appends an axis aligned box as 8 vertices and 12 triangles to the 3mf mesh streams.
void append_box(std::ostream& vertices, std::ostream& triangles, int first_vertex_id, const Vec3d& min, const Vec3d& max)
{
    for (int i = 0; i < 8; ++i) {
        const Vec3d v{(i & 1) ? max.x() : min.x(), (i & 2) ? max.y() : min.y(), (i & 4) ? max.z() : min.z()};
        vertices << "<vertex x=\"" << v.x() << "\" y=\"" << v.y() << "\" z=\"" << v.z() << "\"/>\n";
    }
    static constexpr int faces[12][3] = {
        {0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4},
        {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
    for (const auto& f : faces)
        triangles << "<triangle v1=\"" << first_vertex_id + f[0] << "\" v2=\"" << first_vertex_id + f[1]
                  << "\" v3=\"" << first_vertex_id + f[2] << "\"/>\n";
}

// Writes a 3mf with a single object made of a part and a modifier, laid out the way
// PrusaSlicer < 2.3 stored it: only "slic3rpe:Version3mf" (no "Application") metadata
// in the model file, volume types in Metadata/Slic3r_PE_model.config.
// With prusaslicer_data == false, only a plain 3mf with the same geometry is written.
void write_pre_2_3_3mf(const fs::path& file_path, bool prusaslicer_data)
{
    std::ostringstream vertices, triangles;
    append_box(vertices, triangles, 0, Vec3d{0., 0., 0.}, Vec3d{20., 20., 20.});
    append_box(vertices, triangles, 8, Vec3d{5., 5., 5.}, Vec3d{15., 15., 25.});

    const std::string content_types =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
        "<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
        "</Types>\n";
    const std::string relationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
        "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" "
        "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
        "</Relationships>\n";
    const std::string model =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<model unit=\"millimeter\" xml:lang=\"en-US\" "
        "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
        "xmlns:slic3rpe=\"http://schemas.slic3r.org/3mf/2017/06\">\n" +
        std::string(prusaslicer_data ? "<metadata name=\"slic3rpe:Version3mf\">1</metadata>\n" : "") +
        "<resources>\n<object id=\"1\" type=\"model\">\n<mesh>\n"
        "<vertices>\n" + vertices.str() + "</vertices>\n"
        "<triangles>\n" + triangles.str() + "</triangles>\n"
        "</mesh>\n</object>\n</resources>\n"
        "<build>\n<item objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 100 100 10\"/>\n</build>\n"
        "</model>\n";
    const std::string model_config =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<config>\n"
        "<object id=\"1\" instances_count=\"1\">\n"
        "<metadata type=\"object\" key=\"name\" value=\"box\"/>\n"
        "<volume firstid=\"0\" lastid=\"11\">\n"
        "<metadata type=\"volume\" key=\"name\" value=\"box\"/>\n"
        "</volume>\n"
        "<volume firstid=\"12\" lastid=\"23\">\n"
        "<metadata type=\"volume\" key=\"name\" value=\"modifier\"/>\n"
        "<metadata type=\"volume\" key=\"modifier\" value=\"1\"/>\n"
        "</volume>\n"
        "</object>\n"
        "</config>\n";

    Algorithms::ZipArchive archive = Algorithms::ZipArchive::open(file_path.string(), Algorithms::ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    REQUIRE(archive.add_entry("[Content_Types].xml", content_types.data(), content_types.size()));
    REQUIRE(archive.add_entry("_rels/.rels", relationships.data(), relationships.size()));
    REQUIRE(archive.add_entry("3D/3dmodel.model", model.data(), model.size()));
    if (prusaslicer_data)
        REQUIRE(archive.add_entry("Metadata/Slic3r_PE_model.config", model_config.data(), model_config.size()));
    REQUIRE(archive.close());
}

// Returns the type of the fatal issue thrown by load_3mf(), std::nullopt if it did not throw.
std::optional<Read3mfIssueType> load_3mf_fatal_issue(const fs::path& file_path)
{
    try {
        load_3mf(file_path.string());
    } catch (const Loaded3MFException& e) {
        return e.issue.type;
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("3MF saved by PrusaSlicer < 2.3 is loaded by the legacy loader with modifiers kept", "[3mf]")
{
    // PrusaSlicer < 2.3 did not store the "Application" metadata, which the new loader used
    // to detect old PrusaSlicer 3mfs. These were then loaded as generic 3mfs, ignoring
    // the volume types stored in Metadata/Slic3r_PE_model.config (PD-603).
    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-3mf-pre-2-3-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "pre_2_3.3mf";
    write_pre_2_3_3mf(file_path, true);

    // The new loader must hand the file over to the legacy one (see load_from_project()).
    const std::optional<Read3mfIssueType> fatal_issue = load_3mf_fatal_issue(file_path);
    const Domain::Model legacy_model = load_with_legacy_importer(file_path);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(fatal_issue.has_value());
    CHECK(*fatal_issue == Read3mfIssueType::legacy_loader_required);

    REQUIRE(legacy_model.objects.size() == 1);
    REQUIRE(legacy_model.objects[0]->volumes.size() == 2);
    CHECK(legacy_model.objects[0]->volumes[0]->is_model_part());
    CHECK(legacy_model.objects[0]->volumes[1]->is_modifier());
}

TEST_CASE("3MF without PrusaSlicer metadata is not handed over to the legacy loader", "[3mf]")
{
    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-3mf-generic-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "generic.3mf";
    write_pre_2_3_3mf(file_path, false);

    const std::optional<Read3mfIssueType> fatal_issue = load_3mf_fatal_issue(file_path);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    CHECK_FALSE(fatal_issue.has_value());
}

namespace {

// Writes a 3mf whose root model file is not well-formed XML: an unescaped '&' in the "Title"
// metadata, as PrusaSlicer 2.3.0-rc1 wrote object names (#5577). The "Application" metadata
// is written either before or after the broken line.
void write_3mf_with_invalid_xml(const fs::path& file_path, bool application_first)
{
    const std::string content_types =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
        "<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
        "</Types>\n";
    const std::string relationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
        "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" "
        "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
        "</Relationships>\n";
    const std::string application = "<metadata name=\"Application\">PrusaSlicer-2.3.0-rc1+win64</metadata>\n";
    const std::string title = "<metadata name=\"Title\">Michael & Leah</metadata>\n";
    const std::string model =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<model unit=\"millimeter\" xml:lang=\"en-US\" "
        "xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
        "xmlns:slic3rpe=\"http://schemas.slic3r.org/3mf/2017/06\">\n" +
        (application_first ? application + title : title + application) +
        "<resources>\n</resources>\n<build>\n</build>\n</model>\n";

    Algorithms::ZipArchive archive = Algorithms::ZipArchive::open(file_path.string(), Algorithms::ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    REQUIRE(archive.add_entry("[Content_Types].xml", content_types.data(), content_types.size()));
    REQUIRE(archive.add_entry("_rels/.rels", relationships.data(), relationships.size()));
    REQUIRE(archive.add_entry("3D/3dmodel.model", model.data(), model.size()));
    REQUIRE(archive.close());
}

} // namespace

TEST_CASE("3MF with invalid XML in the root model reports the parse error", "[3mf]")
{
    // The parse error used to be dropped, the file was loaded as an empty generic 3mf
    // and the user only learned that the project is empty.
    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-3mf-invalid-xml-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "invalid_xml.3mf";
    write_3mf_with_invalid_xml(file_path, false);

    std::optional<Read3mfIssue> fatal_issue;
    try {
        load_3mf(file_path.string());
    } catch (const Loaded3MFException& e) {
        fatal_issue = e.issue;
    }
    const tl::expected<Domain::Model, std::string> imported =
        FileLoadingLogic::read_model_from_file(file_path.string(), nullptr);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(fatal_issue.has_value());
    CHECK(fatal_issue->type == Read3mfIssueType::expat_parse_error);
    CHECK_THAT(fatal_issue->msg, Catch::Matchers::ContainsSubstring("3D/3dmodel.model"));
    CHECK_THAT(fatal_issue->msg, Catch::Matchers::ContainsSubstring("at line 3"));

    REQUIRE_FALSE(imported.has_value());
    CHECK_THAT(imported.error(), Catch::Matchers::ContainsSubstring("at line 3"));
}

TEST_CASE("3MF failing in the legacy loader reports the reason", "[3mf]")
{
    // The new loader hands the file over to the legacy one once it reads the "Application"
    // metadata. The parse error found by the legacy loader used to be only logged.
    const fs::path temp_dir = fs::temp_directory_path() / fs::unique_path("slic3r-3mf-invalid-xml-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "invalid_xml_legacy.3mf";
    write_3mf_with_invalid_xml(file_path, true);

    const std::optional<Read3mfIssueType> fatal_issue = load_3mf_fatal_issue(file_path);

    Domain::Model legacy_model;
    Domain::ConfigPack cfg;
    Biz::LegacyPresetMetadata preset_metadata;
    boost::optional<Slic3r::Semver> generator_version;
    Domain::WipeTowersOnBeds wipe_towers;
    Domain::CustomGCodesOnBeds custom_gcodes;
    Biz::VirtualExtrudersConfig virtual_extruders_config;
    std::string legacy_error;
    const bool legacy_loaded_ok = Slic3rLegacy::load_3mf_legacy(
        file_path.string().c_str(),
        cfg,
        preset_metadata,
        &legacy_model,
        false,
        generator_version,
        wipe_towers,
        custom_gcodes,
        virtual_extruders_config,
        &legacy_error
    );
    const tl::expected<Domain::Model, std::string> imported =
        FileLoadingLogic::read_model_from_file(file_path.string(), nullptr);

    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(fatal_issue.has_value());
    CHECK(*fatal_issue == Read3mfIssueType::legacy_loader_required);

    CHECK_FALSE(legacy_loaded_ok);
    CHECK_THAT(legacy_error, Catch::Matchers::ContainsSubstring("3D/3dmodel.model' at line 4"));

    REQUIRE_FALSE(imported.has_value());
    CHECK_THAT(imported.error(), Catch::Matchers::ContainsSubstring("at line 4"));
}

TEST_CASE("3MF round trip keeps the volume mirror flags and matrix", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);

    ModelVolume* volume = project.model().objects.front()->volumes.front();
    const Domain::Transform3d mirrored{
        Domain::Transform3d(Eigen::AngleAxisd(0.3, Vec3d::UnitZ())) * Eigen::Scaling(-1., -1., 1.)
    };
    volume->set_transformation(Domain::Transformation{mirrored});
    volume->set_mirror_axes(Domain::MirrorAxes{{true, true, false}});

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-3mf-test-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "mirror_round_trip.3mf";
    store_3mf(file_path.string(), project);

    const Loaded3MF loaded = load_3mf(file_path.string());
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(loaded.model.objects.size() == 1);
    REQUIRE(loaded.model.objects.front()->volumes.size() == 1);
    const ModelVolume* loaded_volume = loaded.model.objects.front()->volumes.front();
    CHECK(loaded_volume->mirror_axes() == Domain::MirrorAxes{{true, true, false}});
    CHECK(loaded_volume->get_matrix().matrix().isApprox(mirrored.matrix()));
}

namespace {

// Rewrites the PrusaSlicer project file stored in the 3mf by @p edit.
void edit_project_json(
    const fs::path& file_path,
    const std::function<void(nlohmann::ordered_json&)>& edit
)
{
    using Algorithms::ZipArchive;

    std::vector<std::pair<std::string, std::string>> entries;
    {
        ZipArchive archive = ZipArchive::open(file_path.string(), ZipArchive::Mode::Read);
        REQUIRE(archive.is_open());
        for (int index = 0; index < archive.get_num_files(); ++index) {
            mz_zip_archive_file_stat stat;
            REQUIRE(archive.stat_file(index, stat));
            std::string data(stat.m_uncomp_size, '\0');
            REQUIRE(archive.extract_entry_to(index, data.data(), data.size()));
            entries.emplace_back(stat.m_filename, std::move(data));
        }
    }

    bool edited{false};
    for (auto& [name, data] : entries) {
        if (name == Format::ProjectFileConstants::PRUSA_PROJECT_FILEPATH) {
            nlohmann::ordered_json project_json = nlohmann::ordered_json::parse(data);
            edit(project_json);
            data   = project_json.dump();
            edited = true;
        }
    }
    REQUIRE(edited);

    ZipArchive archive = ZipArchive::open(file_path.string(), ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    for (const auto& [name, data] : entries) {
        REQUIRE(archive.add_entry(name, data.data(), data.size()));
    }
    REQUIRE(archive.close());
}

} // namespace

TEST_CASE("3MF with malformed volume or layer range settings is loaded with an issue", "[3mf]")
{
    Project project;
    project.model()             = Test::generate_cubes(1, 1);
    Domain::ModelObject& object = *project.model().objects.front();
    object.volumes.front()->volume_settings.overrides.set("fill_density", Domain::Percentage{30.});
    Domain::VolumeSettings range_settings;
    range_settings.overrides.set("fill_density", Domain::Percentage{40.});
    object.layer_config_ranges[Domain::LayerHeightRange{1., 2.}] = range_settings;

    const fs::path temp_dir =
        fs::temp_directory_path() / fs::unique_path("slic3r-3mf-malformed-%%%%-%%%%");
    fs::create_directories(temp_dir);
    const fs::path file_path = temp_dir / "malformed_settings.3mf";
    store_3mf(file_path.string(), project);

    // The files are written by other applications or edited by hand.
    const std::string malformed_part = GENERATE(
        std::string{"volume settings not an object"},
        std::string{"range configuration not an object"},
        std::string{"range configuration missing"},
        std::string{"range z missing"}
    );
    INFO(malformed_part);
    edit_project_json(
        file_path,
        [&malformed_part](nlohmann::ordered_json& project_json)
        {
            nlohmann::ordered_json& object_json = project_json.at("objects").at(0);
            if (malformed_part == "volume settings not an object") {
                object_json.at("volumes").at(0).at("volume_settings") =
                    nlohmann::ordered_json::array();
            } else if (malformed_part == "range configuration not an object") {
                object_json.at("ranges").at(0).at("configuration") =
                    nlohmann::ordered_json::array();
            } else if (malformed_part == "range configuration missing") {
                object_json.at("ranges").at(0).erase("configuration");
            } else {
                object_json.at("ranges").at(0).erase("zRange");
            }
        }
    );

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    boost::system::error_code cleanup_error;
    fs::remove_all(temp_dir, cleanup_error);

    REQUIRE(loaded->model.objects.size() == 1);
    const Domain::ModelObject& loaded_object = *loaded->model.objects.front();
    if (malformed_part == "volume settings not an object") {
        CHECK(loaded->issues_map.has_issue(Read3mfIssueType::project_volume_config_issue));
        // The volume is loaded with the default settings, the range is unchanged.
        CHECK_FALSE(loaded_object.volumes.front()->volume_settings.overrides.get("fill_density"));
        CHECK(loaded_object.layer_config_ranges.size() == 1);
    } else {
        CHECK((
            loaded->issues_map.has_issue(Read3mfIssueType::project_object_range_config_issue)
            || loaded->issues_map.has_issue(Read3mfIssueType::project_object_range_bad_z1)
        ));
        // The range is skipped, the volume settings are unchanged.
        CHECK(loaded_object.layer_config_ranges.empty());
        CHECK(loaded_object.volumes.front()->volume_settings.overrides.get("fill_density"));
    }
}

// Fork issue #244: the emboss shape of a project written by another application or by hand may
// store "unhealed": false; only true marks the shape as unhealed.
TEST_CASE("3MF emboss shape is unhealed only when its unhealed flag is true", "[3mf][Emboss]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);
    Domain::EmbossShape shape;
    shape.final_shape.is_healed                                    = true;
    project.model().objects.front()->volumes.front()->emboss_shape = shape;

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "emboss_unhealed.3mf";
    store_3mf(file_path.string(), project);

    // Not written by PrusaSlicer for a healed shape: "absent".
    const std::string unhealed =
        GENERATE(std::string{"false"}, std::string{"true"}, std::string{"absent"});
    INFO("unhealed: " << unhealed);
    edit_project_json(
        file_path,
        [&unhealed](nlohmann::ordered_json& project_json)
        {
            nlohmann::ordered_json& shape_json =
                project_json.at("objects").at(0).at("volumes").at(0).at("shape");
            if (unhealed == "absent") {
                shape_json.erase("unhealed");
            } else {
                shape_json["unhealed"] = unhealed == "true";
            }
        }
    );

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    REQUIRE(loaded->model.objects.size() == 1);
    const ModelVolume& volume = *loaded->model.objects.front()->volumes.front();
    REQUIRE(volume.emboss_shape.has_value());
    CHECK(volume.emboss_shape->final_shape.is_healed == (unhealed != "true"));
    CHECK_FALSE(
        loaded->issues_map.has_issue(Read3mfIssueType::project_emboss_shape_is_unhealed_issue)
    );
}

// Fork issue #244: an unhealed shape written by PrusaSlicer itself stays unhealed after loading.
TEST_CASE("3MF emboss shape stored as unhealed loads as unhealed", "[3mf][Emboss]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);
    Domain::EmbossShape shape;
    shape.final_shape.is_healed                                    = false;
    project.model().objects.front()->volumes.front()->emboss_shape = shape;

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "emboss_stored_unhealed.3mf";
    store_3mf(file_path.string(), project);

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    REQUIRE(loaded->model.objects.size() == 1);
    const ModelVolume& volume = *loaded->model.objects.front()->volumes.front();
    REQUIRE(volume.emboss_shape.has_value());
    CHECK_FALSE(volume.emboss_shape->final_shape.is_healed);
}

// Fork issue #244, the same defect in the source of a volume: "isFromInch": false hid
// "isFromMeters": true.
TEST_CASE("3MF volume source reads the meters flag when the inch flag is false", "[3mf]")
{
    Project project;
    project.model() = Test::generate_cubes(1, 1);
    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "source_units.3mf";
    store_3mf(file_path.string(), project);

    struct Flags
    {
        std::optional<bool> inch;
        std::optional<bool> meters;
    };

    const auto row = GENERATE(
        std::tuple{Flags{false, true}, false, true},
        std::tuple{Flags{std::nullopt, true}, false, true},
        std::tuple{Flags{true, std::nullopt}, true, false},
        std::tuple{Flags{true, false}, true, false},
        std::tuple{Flags{false, false}, false, false},
        // Not written by PrusaSlicer; inches win, as before.
        std::tuple{Flags{true, true}, true, false}
    );
    const Flags stored     = std::get<0>(row);
    const bool from_inches = std::get<1>(row);
    const bool from_meters = std::get<2>(row);
    INFO(
        "isFromInch "
        << (stored.inch ? (*stored.inch ? "true" : "false") : "absent")
        << ", isFromMeters "
        << (stored.meters ? (*stored.meters ? "true" : "false") : "absent")
    );
    edit_project_json(
        file_path,
        [&stored](nlohmann::ordered_json& project_json)
        {
            nlohmann::ordered_json& source_json =
                project_json.at("objects").at(0).at("volumes").at(0).at("source");
            source_json.erase("isFromInch");
            source_json.erase("isFromMeters");
            if (stored.inch)
                source_json["isFromInch"] = *stored.inch;
            if (stored.meters)
                source_json["isFromMeters"] = *stored.meters;
        }
    );

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    REQUIRE(loaded->model.objects.size() == 1);
    const ModelVolume& volume = *loaded->model.objects.front()->volumes.front();
    CHECK(volume.source.is_converted_from_inches == from_inches);
    CHECK(volume.source.is_converted_from_meters == from_meters);
}

#ifndef _WIN32
TEST_CASE("3MF store reports a failure to write the model into the archive", "[3mf]")
{
    // Large enough not to fit into the buffer of the file stream nor below the size limit.
    Project project;
    project.model() = Test::generate_cubes(1000, 40);

    Store3mfParam param;
    param.use_production_extension = GENERATE(false, true);
    param.use_uncompressed_version = GENERATE(false, true);
    CAPTURE(param.use_production_extension, param.use_uncompressed_version);

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "full_disk.3mf";

    // The relationships and the content types fit below the limit, the model does not, as when
    // the disk gets full while the model is written.
    const Tests::ScopedFileSizeLimit file_size_limit(2048);
    CHECK_THROWS_AS(store_3mf(file_path.string(), project, param), fs::filesystem_error);
}
#endif

TEST_CASE("A 3MF store which cannot store an object keeps the previous file", "[3mf]")
{
    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "project.3mf";
    Project previous;
    previous.model() = Test::generate_cubes(1, 1);
    store_3mf(file_path.string(), previous);
    const std::string previous_content = read_file(file_path);

    Project project;
    project.model() = Test::generate_cubes(1, 1);
    // An embossed text which is not valid UTF-8 cannot be stored into the project file. No path
    // conversion touches it, so the store fails on every platform.
    project.model().objects.front()->volumes.front()->text_configuration =
        Slic3r::Domain::TextConfiguration{{}, "text-\xff"};
    CHECK_THROWS(store_3mf(file_path.string(), project));

    CHECK(read_file(file_path) == previous_content);
    // No temporary file is left beside it.
    CHECK(entry_count(temp_dir.path()) == 1);
}

#ifndef _WIN32
TEST_CASE("A 3MF store on a full disk keeps the previous file", "[3mf]")
{
    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "project.3mf";
    Project previous;
    previous.model() = Test::generate_cubes(1, 1);
    store_3mf(file_path.string(), previous);
    const std::string previous_content = read_file(file_path);

    // Large enough not to fit below the size limit.
    Project project;
    project.model() = Test::generate_cubes(1000, 40);
    {
        const Tests::ScopedFileSizeLimit file_size_limit(2048);
        CHECK_THROWS_AS(store_3mf(file_path.string(), project), fs::filesystem_error);
    }

    CHECK(read_file(file_path) == previous_content);
    CHECK(entry_count(temp_dir.path()) == 1);
}

TEST_CASE("A project in a folder which allows no new files is not written in place", "[3mf]")
{
    if (::geteuid() == 0) {
        SKIP("The superuser may create files in any folder.");
    }
    const Tests::TestTempDir temp_dir;
    const fs::path folder    = temp_dir.path() / "projects";
    const fs::path file_path = folder / "project.3mf";
    fs::create_directory(folder);
    Project previous;
    previous.model() = Test::generate_cubes(1, 1);
    store_3mf(file_path.string(), previous);
    const std::string previous_content = read_file(file_path);

    // Unlike a physical printer file (ContentSecrecy::Secret), a project is written only
    // atomically here, so that a failed save cannot cut the previous project.
    fs::permissions(folder, fs::owner_read | fs::owner_exe);
    Project project;
    project.model() = Test::generate_cubes(2, 1);
    CHECK_THROWS_AS(store_3mf(file_path.string(), project), fs::filesystem_error);
    fs::permissions(folder, fs::owner_all);

    CHECK(read_file(file_path) == previous_content);
    CHECK(entry_count(folder) == 1);
}
#endif

namespace {

constexpr const char* CORE_NAMESPACE = "http://schemas.microsoft.com/3dmanufacturing/core/2015/02";
constexpr const char* PRODUCTION_NAMESPACE =
    "http://schemas.microsoft.com/3dmanufacturing/production/2015/06";

/**
 * @brief A cube of 10 mm whose triangles carry the given attributes, as a 3MF mesh element.
 *
 * @param triangle_attributes Extra attributes of the first triangles, e.g. paint_color="4".
 */
std::string painted_cube_mesh(const std::vector<std::string>& triangle_attributes)
{
    std::string vertices;
    for (int i = 0; i < 8; ++i) {
        vertices += fmt::format(
            "<vertex x=\"{}\" y=\"{}\" z=\"{}\"/>",
            (i & 1) ? 10 : 0,
            (i & 2) ? 10 : 0,
            (i & 4) ? 10 : 0
        );
    }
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
    for (size_t i = 0; i < std::size(faces); ++i) {
        triangles += fmt::format(
            "<triangle v1=\"{}\" v2=\"{}\" v3=\"{}\"{}{}/>",
            faces[i][0],
            faces[i][1],
            faces[i][2],
            i < triangle_attributes.size() && !triangle_attributes[i].empty() ? " " : "",
            i < triangle_attributes.size() ? triangle_attributes[i] : std::string{}
        );
    }
    return "<mesh><vertices>"
        + vertices
        + "</vertices><triangles>"
        + triangles
        + "</triangles></mesh>";
}

/**
 * @brief Writes a 3MF as BambuStudio does: no PrusaSlicer metadata, painted cubes.
 *
 * @param meshes Attributes of the triangles of each cube, see painted_cube_mesh().
 * @param components Without components the first cube is an object of the root model. Otherwise
 *                   the cubes are objects of 3D/Objects/object_1.model of the production
 *                   extension and one object of the root model has a component per entry, the
 *                   index of its cube, each 20 mm further in X.
 * @param facets_json Optional content of Metadata/Slic3r_facets_annotation.json.
 */
void write_bambu_3mf(
    const fs::path& file_path,
    const std::vector<std::vector<std::string>>& meshes,
    const std::vector<size_t>& components,
    const std::string& facets_json = {}
)
{
    REQUIRE(!meshes.empty());
    const std::string content_types =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>"
        "</Types>";
    const std::string relationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel-1\" "
        "Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/></Relationships>";
    const std::string header = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    const std::string application =
        "<metadata name=\"Application\">BambuStudio-02.00.00.00</metadata>";

    std::string root_model;
    std::string sub_model;
    if (!components.empty()) {
        const size_t root_id = meshes.size() + 1;
        std::string component_elements;
        for (size_t i = 0; i < components.size(); ++i) {
            REQUIRE(components[i] < meshes.size());
            component_elements += fmt::format(
                "<component p:path=\"/3D/Objects/object_1.model\" objectid=\"{}\" "
                "p:UUID=\"0001{:04x}-b206-40ff-9872-83e8017abed1\" "
                "transform=\"1 0 0 0 1 0 0 0 1 {} 0 0\"/>",
                components[i] + 1,
                i,
                20 * i
            );
        }
        root_model =
            header
            + fmt::format(
                "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"{}\" xmlns:p=\"{}\" "
                "requiredextensions=\"p\">",
                CORE_NAMESPACE,
                PRODUCTION_NAMESPACE
            )
            + application
            + fmt::format(
                "<resources><object id=\"{}\" p:UUID=\"00000002-81cb-4c03-9d28-80fed5dfa1dc\" "
                "type=\"model\"><components>{}</components></object></resources>"
                "<build p:UUID=\"2c7c17d8-22b5-4d84-8835-1976022ea369\"><item objectid=\"{}\" "
                "p:UUID=\"00000004-b1ec-4553-aec9-835e5b724bb4\"/></build></model>",
                root_id,
                component_elements,
                root_id
            );
        std::string objects;
        for (size_t i = 0; i < meshes.size(); ++i) {
            objects += fmt::format(
                "<object id=\"{}\" p:UUID=\"0001{:04x}-81cb-4c03-9d28-80fed5dfa1dc\" "
                "type=\"model\">{}</object>",
                i + 1,
                i,
                painted_cube_mesh(meshes[i])
            );
        }
        sub_model =
            header
            + fmt::format(
                "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"{}\" xmlns:p=\"{}\" "
                "xmlns:slic3rpe=\"http://schemas.slic3r.org/3mf/2017/06\" requiredextensions=\"p\">",
                CORE_NAMESPACE,
                PRODUCTION_NAMESPACE
            )
            + "<resources>"
            + objects
            + "</resources><build/></model>";
    } else {
        root_model =
            header
            + fmt::format(
                "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"{}\" "
                "xmlns:slic3rpe=\"http://schemas.slic3r.org/3mf/2017/06\">",
                CORE_NAMESPACE
            )
            + application
            + "<resources><object id=\"1\" type=\"model\">"
            + painted_cube_mesh(meshes.front())
            + "</object></resources><build><item objectid=\"1\"/></build></model>";
    }

    Algorithms::ZipArchive archive =
        Algorithms::ZipArchive::open(file_path.string(), Algorithms::ZipArchive::Mode::Write);
    REQUIRE(archive.is_open());
    REQUIRE(archive.add_entry("[Content_Types].xml", content_types.data(), content_types.size()));
    REQUIRE(archive.add_entry("_rels/.rels", relationships.data(), relationships.size()));
    REQUIRE(archive.add_entry("3D/3dmodel.model", root_model.data(), root_model.size()));
    if (!components.empty()) {
        REQUIRE(archive.add_entry("3D/Objects/object_1.model", sub_model.data(), sub_model.size()));
    }
    if (!facets_json.empty()) {
        REQUIRE(archive.add_entry(
            "Metadata/Slic3r_facets_annotation.json",
            facets_json.data(),
            facets_json.size()
        ));
    }
    REQUIRE(archive.close());
}

/**
 * @brief Writes a 3MF as BambuStudio does with one painted cube.
 *
 * @param in_sub_model The cube is in 3D/Objects/object_1.model of the production extension,
 *                     the root model refers to it by a component.
 */
void write_bambu_style_3mf(
    const fs::path& file_path,
    const std::vector<std::string>& triangle_attributes,
    bool in_sub_model,
    const std::string& facets_json = {}
)
{
    write_bambu_3mf(
        file_path,
        {triangle_attributes},
        in_sub_model ? std::vector<size_t>{0} : std::vector<size_t>{},
        facets_json
    );
}

const ModelVolume& single_volume(const Loaded3MF& loaded)
{
    REQUIRE(loaded.model.objects.size() == 1);
    REQUIRE(loaded.model.objects.front()->volumes.size() == 1);
    return *loaded.model.objects.front()->volumes.front();
}

} // namespace

// Fork issue #245: the painting of BambuStudio and OrcaSlicer is only in the triangles, under
// PrusaSlicer's 2.x attribute or under their own name. 2.9 read both, 3.0 dropped it.
TEST_CASE("3MF without PrusaSlicer metadata keeps the painting of its triangles", "[3mf][Painting]")
{
    const std::string attribute =
        GENERATE(std::string{"paint_color"}, std::string{"slic3rpe:mmu_segmentation"});
    const bool in_sub_model = GENERATE(false, true);
    CAPTURE(attribute, in_sub_model);

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "bambu_painted.3mf";
    // "4" is tool 1 and "8" is tool 2 on the whole triangle.
    write_bambu_style_3mf(file_path, {attribute + "=\"4\"", attribute + "=\"8\""}, in_sub_model);

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    CHECK(loaded->config_containers_data.empty());
    const ModelVolume& volume = single_volume(*loaded);
    REQUIRE(volume.mesh().facets_count() == 12);

    const FacetsAnnotation& facets = volume.mm_segmentation_facets;
    CHECK(facets.get_triangle_as_string(0) == "4");
    CHECK(facets.get_triangle_as_string(1) == "8");
    for (int triangle = 2; triangle < 12; ++triangle) {
        CAPTURE(triangle);
        CHECK(facets.get_triangle_as_string(triangle).empty());
    }
    const std::vector<bool>& used_states = facets.get_data().used_states;
    REQUIRE(used_states.size() > static_cast<size_t>(TriangleStateType::Extruder2));
    CHECK(used_states[static_cast<size_t>(TriangleStateType::NONE)]);
    CHECK(used_states[static_cast<size_t>(TriangleStateType::Extruder1)]);
    CHECK(used_states[static_cast<size_t>(TriangleStateType::Extruder2)]);
    CHECK(volume.is_mm_painted());
}

TEST_CASE(
    "3MF triangle painting prefers PrusaSlicer's attribute and skips a malformed one",
    "[3mf][Painting]"
)
{
    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "bambu_both.3mf";
    write_bambu_style_3mf(
        file_path,
        {"slic3rpe:mmu_segmentation=\"8\" paint_color=\"4\"", "paint_color=\"not hex\""},
        false
    );

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    const FacetsAnnotation& facets = single_volume(*loaded).mm_segmentation_facets;
    CHECK(facets.get_triangle_as_string(0) == "8");
    CHECK(facets.get_triangle_as_string(1).empty());
    CHECK(loaded->issues_map.has_issue(Read3mfIssueType::model_triangle_painting_invalid));
}

// The triangles of a PrusaSlicer 3.0 file carry a copy of the painting for 2.x, its painting is
// Metadata/Slic3r_facets_annotation.json.
TEST_CASE(
    "3MF with PrusaSlicer's painting file ignores the painting of its triangles",
    "[3mf][Painting]"
)
{
    const std::string attribute =
        GENERATE(std::string{"paint_color"}, std::string{"slic3rpe:mmu_segmentation"});
    CAPTURE(attribute);

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "with_facets_json.3mf";
    write_bambu_style_3mf(
        file_path,
        // "C" can not be read, the triangles are not read at all (no issue).
        {attribute + "=\"4\"", attribute + "=\"8\"", "", attribute + "=\"C\""},
        false,
        R"([{"id":1,"mmSegmentationFacets":[{"triangle":2,"dividing":"8"}],"mmSegmentationFacetsVersion":1}])"
    );

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    const FacetsAnnotation& facets = single_volume(*loaded).mm_segmentation_facets;
    CHECK(facets.get_triangle_as_string(0).empty());
    CHECK(facets.get_triangle_as_string(1).empty());
    CHECK(facets.get_triangle_as_string(2) == "8");
    CHECK(facets.get_triangle_as_string(3).empty());
    CHECK_FALSE(facets.get_data().used_states[static_cast<size_t>(TriangleStateType::Extruder1)]);
    CHECK_FALSE(loaded->issues_map.has_issue(Read3mfIssueType::model_triangle_painting_invalid));
}

// Review of #245: the painting is not checked by FacetsAnnotation, a value which is no complete
// split tree made the application abort (TriangleSplittingData::update_used_states()) or read
// past its end (TriangleSelector::deserialize()).
TEST_CASE(
    "3MF triangle painting which is no complete split tree is loaded unpainted",
    "[3mf][Painting]"
)
{
    // Read from the last digit: "841" is a triangle split in two, painted with tool 1 and tool 2.
    const std::string invalid = GENERATE(
        std::string{"C"}, // a leaf with an extended state, the state is missing
        std::string{"3"}, // split in four, the children are missing
        std::string{"A"}, // split in three, the children are missing
        std::string{"4444F"}, // split in four with special side 3, no such vertex
        std::string{"444E"}, // split in three with special side 3
        std::string{"44D"}, // split in two with special side 3
        std::string{"4444B"}, // split in four with a special side
        std::string{"FFEC"}, // state 255 + 17, above the last state
        std::string{"84"}, // "841" without its root: a leaf followed by extra data
        std::string{"41"}, // "841" without its last child
        std::string{"4841"}, // "841" followed by extra data
        std::string{"0c"}, // lower case
        std::string{"c"},
        std::string((1 << 20) + 1, '4') // longer than any painting
    );
    CAPTURE(invalid.substr(0, 16), invalid.size());

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "invalid_painting.3mf";
    // The invalid value on two triangles of each of two cubes, reported once per file.
    const std::vector<std::string> cube{
        "paint_color=\"4\"",
        "paint_color=\"" + invalid + "\"",
        "",
        "slic3rpe:mmu_segmentation=\"" + invalid + "\""
    };
    write_bambu_3mf(file_path, {cube, cube}, {0, 1});

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    REQUIRE(loaded->model.objects.size() == 1);
    REQUIRE(loaded->model.objects.front()->volumes.size() == 2);
    for (const ModelVolume* volume : loaded->model.objects.front()->volumes) {
        const FacetsAnnotation& facets = volume->mm_segmentation_facets;
        CHECK(facets.get_triangle_as_string(0) == "4");
        CHECK(facets.get_triangle_as_string(1).empty());
        CHECK(facets.get_triangle_as_string(3).empty());
        const std::vector<bool>& used_states = facets.get_data().used_states;
        CHECK(std::count(used_states.begin(), used_states.end(), true) == 2);
    }
    const auto issues = std::count_if(
        loaded->issues_map.issues.begin(),
        loaded->issues_map.issues.end(),
        [](const Read3mfIssue& issue)
        { return issue.type == Read3mfIssueType::model_triangle_painting_invalid; }
    );
    REQUIRE(issues == 1);
    const auto issue = std::find_if(
        loaded->issues_map.issues.begin(),
        loaded->issues_map.issues.end(),
        [](const Read3mfIssue& issue)
        { return issue.type == Read3mfIssueType::model_triangle_painting_invalid; }
    );
    CHECK(issue->msg.starts_with("4 triangles "));
    CHECK(issue->sources.empty());
}

TEST_CASE(
    "3MF triangle painting of split triangles and extended states is kept as written",
    "[3mf][Painting]"
)
{
    // Only triangles 3, 5, 7, 9 and 11 are painted. "0C" is tool 3, "CC" tool 15, "841" a
    // triangle split in two with tool 1 and tool 2, "849" the same split at vertex 2, "8CC141" a
    // triangle split in two with tool 1 and a child split again with tool 15 and tool 2.
    std::vector<std::string> cube(12);
    cube[3]  = "paint_color=\"849\"";
    cube[5]  = "paint_color=\"0C\"";
    cube[7]  = "slic3rpe:mmu_segmentation=\"\" paint_color=\"CC\"";
    cube[9]  = "paint_color=\"841\"";
    cube[11] = "slic3rpe:mmu_segmentation=\"8CC141\"";
    CAPTURE(cube);

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "split_painting.3mf";
    write_bambu_style_3mf(file_path, cube, GENERATE(false, true));

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    CHECK_FALSE(loaded->issues_map.has_issue(Read3mfIssueType::model_triangle_painting_invalid));
    const FacetsAnnotation& facets = single_volume(*loaded).mm_segmentation_facets;
    for (int triangle = 0; triangle < 12; ++triangle) {
        CAPTURE(triangle);
        // An empty slic3rpe:mmu_segmentation falls back to paint_color, as in 2.9.
        const std::string expected = triangle == 3 ?
            "849" :
            triangle == 5 ?
            "0C" :
            triangle == 7 ?
            "CC" :
            triangle == 9 ?
            "841" :
            triangle == 11 ?
            "8CC141" :
            "";
        CHECK(facets.get_triangle_as_string(triangle) == expected);
    }
    const std::vector<bool>& used_states = facets.get_data().used_states;
    for (const size_t state : {1, 2, 3, 15}) {
        CAPTURE(state);
        REQUIRE(state < used_states.size());
        CHECK(used_states[state]);
    }
}

TEST_CASE("3MF triangle painting is kept for each part of a multi-part object", "[3mf][Painting]")
{
    const std::vector<std::string> painted{"paint_color=\"4\"", "", "paint_color=\"8\""};
    const std::vector<std::string> unpainted{};
    // Two different meshes, only the second painted, or one painted mesh used twice.
    const bool shared_mesh = GENERATE(false, true);
    CAPTURE(shared_mesh);

    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "parts.3mf";
    if (shared_mesh) {
        write_bambu_3mf(file_path, {painted}, {0, 0});
    } else {
        write_bambu_3mf(file_path, {unpainted, painted}, {0, 1});
    }

    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));
    REQUIRE(loaded->model.objects.size() == 1);
    const auto& volumes = loaded->model.objects.front()->volumes;
    REQUIRE(volumes.size() == 2);
    for (size_t i = 0; i < volumes.size(); ++i) {
        CAPTURE(i);
        const FacetsAnnotation& facets = volumes[i]->mm_segmentation_facets;
        if (!shared_mesh && i == 0) {
            CHECK_FALSE(volumes[i]->is_mm_painted());
            continue;
        }
        CHECK(facets.get_triangle_as_string(0) == "4");
        CHECK(facets.get_triangle_as_string(1).empty());
        CHECK(facets.get_triangle_as_string(2) == "8");
    }
}

TEST_CASE(
    "The painting of a 3MF without configuration is told about only for missing material slots",
    "[3mf][Painting]"
)
{
    // Painted with tool 2 and tool 15.
    const Tests::TestTempDir temp_dir;
    const fs::path file_path = temp_dir.path() / "slots.3mf";
    write_bambu_style_3mf(file_path, {"paint_color=\"8\"", "paint_color=\"CC\""}, false);
    std::optional<Loaded3MF> loaded;
    REQUIRE_NOTHROW(loaded = load_3mf(file_path.string()));

    const auto virtual_extruders = [](std::initializer_list<unsigned int> ids)
    {
        Domain::VirtualExtruders result;
        for (const unsigned int id : ids) {
            result.push_back(Domain::VirtualExtruder{.id = id});
        }
        return result;
    };
    const auto text = [&loaded](size_t slots, const Domain::VirtualExtruders& ves)
    { return FileLoadingLogic::painting_tool_count_text(loaded->model, "slots.3mf", slots, ves); };
    const std::string exact_one =
        "The painting of slots.3mf uses material slot 15, but the printer has only 1 material "
        "slot. Areas painted with a missing slot are printed with the material of their part. "
        "Select a printer with at least 15 material slots to print them as painted.";

    SECTION("Slots above the printer and its virtual extruders print with the part's material")
    {
        CHECK(text(1, {}) == exact_one);
        // Tool 2 is a virtual extruder, tool 15 is above it.
        CHECK(text(1, virtual_extruders({2})) == exact_one);
        CHECK(
            text(5, {})
            == "The painting of slots.3mf uses material slot 15, but the printer has only 5 "
               "material slots. Areas painted with a missing slot are printed with the material of "
               "their part. Select a printer with at least 15 material slots to print them as "
               "painted."
        );
    }
    SECTION("A slot between the printer and its virtual extruders is not claimed to print")
    {
        // Tools 2 and 15 are below virtual extruder 16, slicing keeps their states.
        CHECK(
            text(1, virtual_extruders({16}))
            == "The painting of slots.3mf uses material slot 15, but the printer has only 1 "
               "material slot. Areas painted with a missing slot are not printed as painted. "
               "Select a printer with at least 15 material slots to print them as painted."
        );
    }
    SECTION("No text when every tool is a slot or a virtual extruder")
    {
        CHECK(text(15, {}).empty());
        CHECK(text(1, virtual_extruders({2, 15})).empty());
        CHECK(text(2, virtual_extruders({15})).empty());
    }
}
