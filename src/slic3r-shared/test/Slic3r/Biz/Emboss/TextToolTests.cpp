#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Emboss/Emboss.hpp"
#include "Slic3r/Biz/Emboss/EmbossJob.hpp"
#include "Slic3r/Biz/Emboss/IFontManager.hpp"
#include "Slic3r/Biz/Emboss/TextPresetManager.hpp"
#include "Slic3r/Biz/Emboss/TextLines.hpp"
#include "Slic3r/Biz/Emboss/TextShapeProvider.hpp"
#include "Slic3r/Biz/Algorithms/Model.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem.hpp>

#include <chrono>
#include <memory>
#include <numbers>
#include <string>
#include <thread>
#include <utility>
#include <algorithm>
#include <vector>
#include <iterator>

#include <boost/nowide/fstream.hpp>

#include "Slic3r/TestUtils/ScopedFileSizeLimit.hpp"

using namespace Slic3r;
using Biz::Platform::PlatformServices;

namespace {
// Fonts shipped in the resources, opened as files: the tests do not depend on the installed fonts.
class FileFontManager : public Biz::Emboss::IFontManager
{
public:
    const Domain::FontList& get_fonts() override
    {
        return m_fonts;
    }

    std::unique_ptr<const Domain::FontFile> open(const Domain::FontDescriptor& descriptor) override
    {
        return Biz::Emboss::create_font_file(descriptor.path.c_str());
    }

    Descriptor get_current_descriptor(const Domain::FontDescriptor& descriptor) override
    {
        return descriptor;
    }

    Domain::FontDescriptor::Type get_current_type() const override
    {
        return Domain::FontDescriptor::Type::file_path;
    }

    Domain::FontList create_favorit() override
    {
        return m_fonts;
    }

private:
    Domain::FontList m_fonts{Domain::FontDescriptor{
        .name = "Noto Sans",
        .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSans-Regular.ttf",
        .type = Domain::FontDescriptor::Type::file_path
    }};
};

struct TextToolFixture
{
    TextToolFixture() : m_previous_data_dir(Slic3r::data_dir())
    {
        using namespace Slic3r::Biz;
        PlatformServices::instance().set_secret_store(std::make_unique<SecretStoreDummy>());
        PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        PlatformServices::instance().set_job_manager(
            std::make_unique<Platform::JobManager::JobManager>(dispatcher)
        );
        Slic3r::set_data_dir((temp.path() / "data").string());

        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
        project_interactor->preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor->new_project();
        preset_manager = std::make_unique<Emboss::TextPresetManager>(
            font_manager,
            (temp.path() / "text_presets.cereal").string(),
            *project_interactor
        );
        preset_manager->init();
    }

    ~TextToolFixture()
    {
        preset_manager.reset();
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();
        PlatformServices::instance().set_app_instance_message_handler(nullptr);
        PlatformServices::instance().set_job_manager(nullptr);
        Slic3r::set_data_dir(m_previous_data_dir);
    }

    Domain::Project& selected_project()
    {
        return workbench.project(project_interactor->selected_project_id());
    }

    // Runs the main thread until the emboss job is finished.
    void wait_for_emboss_job()
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (std::chrono::steady_clock::now() < deadline) {
            const bool dispatched = dispatcher.dispatch_enqueued();
            if (!dispatched && !PlatformServices::instance().job_manager().has_job("EmbossJob"))
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        FAIL("The emboss job did not finish.");
    }

    Tests::TestTempDir temp;
    App::Platform::StdMainThreadDispatcher dispatcher;
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Domain::Workbench workbench;
    std::unique_ptr<Biz::ProjectInteractor> project_interactor;
    FileFontManager font_manager;
    std::unique_ptr<Biz::Emboss::TextPresetManager> preset_manager;
    // Issues reported by the jobs. A job reports them through the dispatcher, which is drained when
    // the fixture is destroyed.
    std::vector<Biz::Emboss::JobIssue> issues;

private:
    std::string m_previous_data_dir;
};
} // namespace

TEST_CASE_METHOD(
    TextToolFixture,
    "A font which does not open keeps the open font of the text",
    "[Emboss]"
)
{
    // A font file of a project, which is moved away while the text tool is open.
    const Tests::TestTempDir dir;
    const boost::filesystem::path moved = dir.path() / "Moved.ttf";
    boost::filesystem::copy_file(
        std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSans-Regular.ttf", moved
    );
    const Domain::FontDescriptor project_font{
        .name = "Moved", .path = moved.string(), .type = Domain::FontDescriptor::Type::file_path
    };
    REQUIRE(preset_manager->set_font_if_opens(project_font));
    boost::filesystem::remove(moved);

    const Domain::FontDescriptor missing{
        .name = "Missing",
        .path = (dir.path() / "Missing.ttf").string(),
        .type = Domain::FontDescriptor::Type::file_path
    };
    CHECK_FALSE(preset_manager->set_font_if_opens(missing));

    CHECK(preset_manager->get_preset().emboss_style.descriptor.path == project_font.path);
    REQUIRE(preset_manager->open_font());
    // The text is still embossed with the font in memory.
    Biz::Emboss::FontFileWithCache font = preset_manager->get_font_file_with_cache();
    CHECK_FALSE(Biz::Emboss::text2vshapes(font, L"Text", preset_manager->get_font_prop()).empty());
}

TEST_CASE_METHOD(
    TextToolFixture,
    "A text whose font file is missing keeps its font until another font is selected",
    "[Emboss]"
)
{
    // The settings of a text of a project whose font file was moved or deleted.
    const Tests::TestTempDir dir;
    Biz::Emboss::TextPresetManager::Preset text_preset = preset_manager->get_preset();
    const Domain::FontDescriptor moved{
        .name = "Moved",
        .path = (dir.path() / "Moved.ttf").string(),
        .type = Domain::FontDescriptor::Type::file_path
    };
    text_preset.emboss_style.descriptor      = moved;
    text_preset.emboss_style.prop.size_in_mm = 7.f;
    SECTION("The text has a preset name which is not stored")
    {
        text_preset.emboss_style.descriptor.name = "Not stored";
    }
    SECTION("The text has the name of a stored preset whose font opens")
    {
        const Biz::Emboss::TextPresetManager::Preset& stored =
            preset_manager->get_presets().front();
        REQUIRE(preset_manager->load_preset(0));
        REQUIRE(preset_manager->get_stored_preset() != nullptr);
        text_preset.emboss_style.descriptor.name = stored.emboss_style.descriptor.name;
    }
    const Domain::FontDescriptor text_font = text_preset.emboss_style.descriptor;

    CHECK_FALSE(preset_manager->load_text_preset(text_preset));
    // The text keeps its settings and font, and no stored preset is active.
    CHECK(preset_manager->get_font_prop().size_in_mm == 7.f);
    CHECK(preset_manager->get_preset().emboss_style.descriptor == text_font);
    CHECK(preset_manager->get_stored_preset() == nullptr);
    // Without an open font no text is embossed, so the mesh of the text is kept.
    CHECK_FALSE(preset_manager->open_font());
    CHECK_FALSE(preset_manager->get_font_file_with_cache().has_value());

    // The user selects another font.
    const Domain::FontDescriptor selected{
        .name = "Noto Sans",
        .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSans-Regular.ttf",
        .type = Domain::FontDescriptor::Type::file_path
    };
    REQUIRE(preset_manager->set_font_if_opens(selected));
    CHECK(preset_manager->get_preset().emboss_style.descriptor.path == selected.path);
    CHECK(preset_manager->get_font_prop().size_in_mm == 7.f);
    Biz::Emboss::FontFileWithCache font = preset_manager->get_font_file_with_cache();
    size_t points                       = 0;
    for (const Domain::ExPolygonsWithId& shape :
         Biz::Emboss::text2vshapes(font, L"Text", preset_manager->get_font_prop()))
        for (const Domain::ExPolygon& expoly : shape.expoly)
            points += expoly.contour.points.size();
    CHECK(points > 0);
}

TEST_CASE_METHOD(
    TextToolFixture,
    "A text whose font opens keeps its font when the stored preset of its name does not open",
    "[Emboss]"
)
{
    // The stored preset of the name of the text uses a font file which was moved.
    const Tests::TestTempDir dir;
    REQUIRE(preset_manager->load_preset(0));
    preset_manager->set_font(
        Domain::FontDescriptor{
            .name = "Moved",
            .path = (dir.path() / "Moved.ttf").string(),
            .type = Domain::FontDescriptor::Type::file_path
        }
    );
    REQUIRE(preset_manager->store_presets());
    const std::string stored_name =
        preset_manager->get_presets().front().emboss_style.descriptor.name;
    REQUIRE_FALSE(preset_manager->load_preset(0));

    // The text of a project uses a font which opens.
    const Domain::FontDescriptor text_font{
        .name = stored_name,
        .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSans-Regular.ttf",
        .type = Domain::FontDescriptor::Type::file_path
    };
    Biz::Emboss::TextPresetManager::Preset text_preset = preset_manager->get_preset();
    text_preset.emboss_style.descriptor                = text_font;
    text_preset.emboss_style.prop.size_in_mm           = 7.f;

    CHECK(preset_manager->load_text_preset(text_preset));
    CHECK(preset_manager->get_preset().emboss_style.descriptor == text_font);
    CHECK(preset_manager->get_font_prop().size_in_mm == 7.f);
    CHECK(preset_manager->get_stored_preset() == nullptr);
    CHECK(preset_manager->open_font());
}

TEST_CASE_METHOD(
    TextToolFixture,
    "Clearing the glyph cache keeps the glyphs of a running text job",
    "[Emboss]"
)
{
    // A text job copies the font with its glyph cache and fills the cache in its thread.
    Biz::Emboss::FontFileWithCache job_font = preset_manager->get_font_file_with_cache();
    REQUIRE(job_font.has_value());
    Biz::Emboss::text2vshapes(job_font, L"Text", preset_manager->get_font_prop());
    const size_t job_glyphs = job_font.cache->size();
    REQUIRE(job_glyphs > 0);

    // A change of e.g. the char gap clears the cache in the main thread while the job runs.
    preset_manager->clear_glyph_cache();

    CHECK(job_font.cache->size() == job_glyphs);
    CHECK(preset_manager->get_font_file_with_cache().cache->empty());
}

#ifndef _WIN32
TEST_CASE_METHOD(
    TextToolFixture,
    "Text styles which cannot be stored keep the stored file",
    "[Emboss]"
)
{
    const std::string path = (temp.path() / "text_presets.cereal").string();
    const auto read_styles = [&path]
    {
        boost::nowide::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    };
    REQUIRE(preset_manager->store_presets(false, false));
    const std::string previous = read_styles();
    REQUIRE(previous.size() > 1);

    {
        // Storing the styles fails part way, as on a full disk.
        const Tests::ScopedFileSizeLimit limit(previous.size() / 2);
        preset_manager->store_presets(false, false);
    }
    CHECK(read_styles() == previous);
}
#endif

TEST_CASE_METHOD(
    TextToolFixture,
    "Text using the surface is updated when no other part of the object has a surface",
    "[Emboss]"
)
{
    selected_project().model()  = Slic3r::Test::generate_cubes(1, 1);
    Domain::ModelObject& object = *selected_project().model().objects.front();
    Domain::ModelVolume& text   = *object.volumes.front();
    const size_t cube_triangles = text.mesh().its.indices.size();
    // A modifier is not printed, so the text has no surface to be projected on.
    Biz::Algorithms::ModelObject::add_volume(
        &object,
        Domain::TriangleMesh(text.mesh()),
        Domain::ModelVolumeType::PARAMETER_MODIFIER
    );
    // A part without triangles has no surface either, but the text is not the only part any more.
    Biz::Algorithms::ModelObject::
        add_volume(&object, Domain::TriangleMesh(), Domain::ModelVolumeType::MODEL_PART);

    const Domain::TextConfiguration
        text_config{.style = preset_manager->get_preset().emboss_style, .text = "A"};
    const Domain::EmbossProjection projection{.depth = 1., .use_surface = true};
    text.text_configuration = text_config;

    Biz::Emboss::UpdateVolumeParams params{
        .base =
            Biz::Emboss::BaseData{
                .tri_mesh =
                    Biz::Emboss::TriMeshBaseData{
                        .shape_provider = std::make_unique<Biz::Emboss::TextShapeProvider>(
                            text_config,
                            projection,
                            Biz::Emboss::TextLines{},
                            preset_manager->get_font_file_with_cache()
                        ),
                        .is_outside = true
                    },
                .project_interactor = *project_interactor,
                .project_id         = project_interactor->selected_project_id(),
                .volume_name        = "A",
                .issue_fn = [this](Biz::Emboss::JobIssue issue) { issues.push_back(issue); }
            },
        .volume_id   = text.id(),
        .instance_id = object.instances.front()->id()
    };
    REQUIRE(Biz::Emboss::start_update_volume(std::move(params), text));
    wait_for_emboss_job();

    // The text is created without the surface.
    const Domain::ModelVolumePtrs& volumes = selected_project().model().objects.front()->volumes;
    const auto updated_it                  = std::find_if(
        volumes.begin(),
        volumes.end(),
        [](const Domain::ModelVolume* volume) { return volume->is_text(); }
    );
    REQUIRE(updated_it != volumes.end());
    const Domain::ModelVolume& updated = **updated_it;
    CHECK(updated.is_model_part());
    CHECK(issues.empty());
    CHECK(updated.mesh().its.indices.size() != cube_triangles);
    // The stored text does not use the surface any more.
    REQUIRE(updated.emboss_shape.has_value());
    CHECK_FALSE(updated.emboss_shape->projection.use_surface);
}

namespace {
// A text volume facing +x at the given position of the object.
Domain::Transform3d text_transformation(const Domain::Vec3d& position)
{
    Domain::Transform3d result = Domain::Transform3d::Identity();
    result.translate(position);
    result.rotate(Eigen::AngleAxisd(std::numbers::pi / 2, Domain::Vec3d::UnitY()));
    return result;
}

struct SurfaceTextFixture : TextToolFixture
{
    // An object with the printable part and a text volume of the given type.
    void create_object(
        Domain::TriangleMesh&& part,
        const Domain::Transform3d& text_tr,
        Domain::ModelVolumeType type
    )
    {
        Domain::Model& model = selected_project().model();
        model                = Domain::Model{};
        Domain::ModelObject* object =
            Biz::Algorithms::Model::add_object(&model, "Object", "", std::move(part));
        object->add_instance();
        Domain::ModelVolume* text = Biz::Algorithms::ModelObject::
            add_volume(object, Biz::Algorithms::TriangleMesh::make_cube(1, 1, 1), type);
        text->set_transformation(text_tr);
        text->text_configuration = Domain::
            TextConfiguration{.style = preset_manager->get_preset().emboss_style, .text = "Text"};
    }

    // The text volume; an update replaces it.
    Domain::ModelVolume& text_volume()
    {
        Domain::ModelObject& object = *selected_project().model().objects.front();
        const auto it               = std::find_if(
            object.volumes.begin(),
            object.volumes.end(),
            [](const Domain::ModelVolume* v) { return v->is_text(); }
        );
        REQUIRE(it != object.volumes.end());
        return **it;
    }

    // Updates the text as the text tool does after a change of its settings.
    void update_text(const Domain::FontProp& prop, double depth, bool use_surface)
    {
        Domain::ModelVolume& text = text_volume();
        Domain::TextConfiguration
            config{.style = preset_manager->get_preset().emboss_style, .text = "Text"};
        config.style.prop = prop;
        const Domain::EmbossProjection projection{.depth = depth, .use_surface = use_surface};
        Biz::Emboss::FontFileWithCache font = preset_manager->get_font_file_with_cache();
        Biz::Emboss::TextLines lines;
        if (prop.per_glyph)
            lines = Biz::Emboss::create_text_lines(
                text.get_matrix(),
                Biz::Emboss::prepare_volumes_to_slice(text),
                *font.font_file,
                prop,
                1
            );
        Biz::Emboss::UpdateVolumeParams params{
            .base =
                Biz::Emboss::BaseData{
                    .tri_mesh =
                        Biz::Emboss::TriMeshBaseData{
                            .shape_provider = std::make_unique<
                                Biz::Emboss::
                                    TextShapeProvider>(config, projection, std::move(lines), font),
                            .is_outside = text.is_model_part()
                        },
                    .project_interactor = *project_interactor,
                    .project_id         = project_interactor->selected_project_id(),
                    .volume_name        = "Text",
                    .issue_fn = [this](Biz::Emboss::JobIssue issue) { issues.push_back(issue); }
                },
            .volume_id   = text.id(),
            .instance_id = selected_project().model().objects.front()->instances.front()->id()
        };
        REQUIRE(Biz::Emboss::start_update_volume(std::move(params), text));
        wait_for_emboss_job();

        CHECK(issues.empty());
        const Domain::ModelVolume& updated = text_volume();
        CHECK_FALSE(updated.mesh().its.indices.empty());
        REQUIRE(updated.emboss_shape.has_value());
        CHECK(updated.emboss_shape->projection.use_surface == use_surface);
        CHECK(updated.emboss_shape->projection.depth == depth);
        REQUIRE(updated.text_configuration.has_value());
        CHECK(updated.text_configuration->style.prop.size_in_mm == prop.size_in_mm);
        CHECK(updated.text_configuration->style.prop.per_glyph == prop.per_glyph);
    }
};
} // namespace

// Reported workflow of #118: a text modifier above a ring, "Use surface" and "Per glyph" toggled.
TEST_CASE_METHOD(
    SurfaceTextFixture,
    "Text modifier above a ring is updated while its projection is toggled",
    "[Emboss]"
)
{
    // A ring of about 260 000 triangles, the text at its outer side.
    create_object(
        Biz::Algorithms::TriangleMesh::make_torus(20., 5.),
        text_transformation({25., 0., 0.}),
        Domain::ModelVolumeType::PARAMETER_MODIFIER
    );
    Domain::FontProp prop = preset_manager->get_font_prop();
    prop.size_in_mm       = 5.f;

    update_text(prop, 2., true);
    prop.per_glyph = true;
    update_text(prop, 2., true);
    update_text(prop, 2., false);
    update_text(prop, 2., true);
    prop.per_glyph = false;
    update_text(prop, 2., true);
}

// Reported workflow of #120: the height and the depth of a text on a cylinder are edited.
TEST_CASE_METHOD(
    SurfaceTextFixture,
    "Text on a cylinder is updated while its height and depth are edited",
    "[Emboss]"
)
{
    create_object(
        Biz::Algorithms::TriangleMesh::make_cylinder(10., 20.),
        text_transformation({10., 0., 10.}),
        Domain::ModelVolumeType::MODEL_PART
    );
    Domain::FontProp prop = preset_manager->get_font_prop();

    for (const float height : {5.f, 8.f, 12.f}) {
        prop.size_in_mm = height;
        for (const double depth : {1., 3., 6.})
            update_text(prop, depth, true);
    }
}

TEST_CASE_METHOD(
    TextToolFixture,
    "A text keeps the face of its font collection after a change of the font",
    "[Emboss]"
)
{
    // The second face (Korean) of a font collection, e.g. a text of a project made with 2.x.
    const Domain::FontDescriptor collection{
        .name = "Noto Sans CJK",
        .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSansCJK-Regular.ttc",
        .type = Domain::FontDescriptor::Type::file_path
    };
    preset_manager->get_font_prop().collection_number = 1;
    REQUIRE(preset_manager->set_font_if_opens(collection));
    REQUIRE(preset_manager->get_font_file_with_cache().font_file->infos.size() > 1);

    // Letters whose shapes differ between the faces of the collection.
    const std::wstring text = L"\u8FD4\u9AA8";
    // The points of the shape of the text.
    const auto shape_points = [this, &text](const Domain::FontProp& prop)
    {
        Biz::Emboss::FontFileWithCache font = preset_manager->get_font_file_with_cache();
        // The glyph cache does not know the face, so each face gets its own.
        font.cache = std::make_shared<Biz::Emboss::Glyphs>();
        std::vector<std::pair<long long, long long>> points;
        const auto add = [&points](const Domain::Polygon& polygon)
        {
            for (const Domain::Point& point : polygon.points)
                points.emplace_back(point.x(), point.y());
        };
        for (const Domain::ExPolygonsWithId& shape : Biz::Emboss::text2vshapes(font, text, prop))
            for (const Domain::ExPolygon& expoly : shape.expoly) {
                add(expoly.contour);
                for (const Domain::Polygon& hole : expoly.holes)
                    add(hole);
            }
        return points;
    };
    const auto second_face           = shape_points(preset_manager->get_font_prop());
    Domain::FontProp first_face_prop = preset_manager->get_font_prop();
    first_face_prop.collection_number.reset();
    REQUIRE_FALSE(second_face.empty());
    REQUIRE(shape_points(first_face_prop) != second_face);

    SECTION("a font which does not open")
    {
        const Tests::TestTempDir dir;
        CHECK_FALSE(preset_manager->set_font_if_opens(
            Domain::FontDescriptor{
                .name = "Missing",
                .path = (dir.path() / "Missing.ttf").string(),
                .type = Domain::FontDescriptor::Type::file_path
            }
        ));
    }
    SECTION("a font with one face, then the font collection again (Revert)")
    {
        REQUIRE(preset_manager->set_font_if_opens(
            Domain::FontDescriptor{
                .name = "Noto Sans",
                .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSans-Regular.ttf",
                .type = Domain::FontDescriptor::Type::file_path
            }
        ));
        // The font with one face embosses with its face.
        Biz::Emboss::FontFileWithCache font = preset_manager->get_font_file_with_cache();
        CHECK_FALSE(
            Biz::Emboss::text2vshapes(font, L"Text", preset_manager->get_font_prop()).empty()
        );
        REQUIRE(preset_manager->set_font_if_opens(collection));
    }
    CHECK(preset_manager->get_font_prop().collection_number == 1u);
    CHECK(shape_points(preset_manager->get_font_prop()) == second_face);
}

TEST_CASE_METHOD(
    TextToolFixture,
    "Texts with the same font and different glyph settings keep their glyphs",
    "[Emboss]"
)
{
    // Two texts of a project with the same font file, which differ in a setting of the glyphs.
    const Domain::FontDescriptor collection{
        .name = "Noto Sans CJK",
        .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSansCJK-Regular.ttc",
        .type = Domain::FontDescriptor::Type::file_path
    };
    REQUIRE(preset_manager->set_font_if_opens(collection));
    Biz::Emboss::TextPresetManager::Preset first_text = preset_manager->get_preset();
    first_text.emboss_style.prop.collection_number.reset();
    first_text.emboss_style.prop.skew.reset();
    Biz::Emboss::TextPresetManager::Preset second_text = first_text;
    // Letters whose shapes differ between the faces of the collection.
    std::wstring text = L"\u8FD4\u9AA8";
    SECTION("another face of the font collection (e.g. Japanese and Korean)")
    {
        second_text.emboss_style.prop.collection_number = 1;
    }
    SECTION("another skew")
    {
        second_text.emboss_style.prop.skew = 0.5f;
        text                               = L"T";
    }

    // The shapes of the text of the active preset with the glyph cache of the preset manager.
    const auto emboss = [this, &text]()
    {
        Biz::Emboss::FontFileWithCache font = preset_manager->get_font_file_with_cache();
        return Biz::Emboss::text2vshapes(font, text, preset_manager->get_font_prop());
    };
    const auto points = [](const Domain::ExPolygonsWithIds& shapes)
    {
        std::vector<std::pair<long long, long long>> result;
        for (const Domain::ExPolygonsWithId& shape : shapes)
            for (const Domain::ExPolygon& expoly : shape.expoly)
                for (const Domain::Point& point : expoly.contour.points)
                    result.emplace_back(point.x(), point.y());
        return result;
    };

    // The text tool loads a text by its preset, as for a selection of the text.
    preset_manager->get_preset() = first_text;
    const auto first_shapes      = points(emboss());
    preset_manager->get_preset() = second_text;
    const auto second_shapes     = points(emboss());
    REQUIRE_FALSE(first_shapes.empty());
    CHECK(second_shapes != first_shapes);

    // The shapes of the second text, from a cache of their own.
    Biz::Emboss::FontFileWithCache own_cache = preset_manager->get_font_file_with_cache();
    own_cache.cache                          = std::make_shared<Biz::Emboss::Glyphs>();
    CHECK(
        points(Biz::Emboss::text2vshapes(own_cache, text, preset_manager->get_font_prop()))
        == second_shapes
    );

    // The first text again.
    preset_manager->get_preset() = first_text;
    CHECK(points(emboss()) == first_shapes);
}
