#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Emboss/Emboss.hpp"
#include "Slic3r/Biz/Emboss/EmbossJob.hpp"
#include "Slic3r/Biz/Emboss/IFontManager.hpp"
#include "Slic3r/Biz/Emboss/TextPresetManager.hpp"
#include "Slic3r/Biz/Emboss/TextShapeProvider.hpp"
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

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <algorithm>
#include <vector>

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
