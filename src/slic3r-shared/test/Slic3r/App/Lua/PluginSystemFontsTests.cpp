#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Lua/PluginDialog.hpp"
#include "Slic3r/App/Lua/PluginSystem.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Emboss/IFontManager.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"
#include "Slic3r/App/Yoga/ImGuiFixture.hpp"

#include <memory>

using namespace Slic3r;

namespace {
// Counts the requests that list the installed fonts, which can be slow.
class CountingFontManager : public Biz::Emboss::IFontManager
{
public:
    const Domain::FontList& get_fonts() override
    {
        ++font_listings;
        return m_fonts;
    }

    std::unique_ptr<const Domain::FontFile> open(const Domain::FontDescriptor&) override
    {
        return nullptr;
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
        ++font_listings;
        return m_fonts;
    }

    int font_listings = 0;

private:
    Domain::FontList m_fonts{Domain::FontDescriptor{
        .name = "Default font",
        .path = "NotoSans-Regular.ttf",
        .type = Domain::FontDescriptor::Type::file_path
    }};
};

// The plugin dialog is an ImGui dialog.
struct PluginSystemFixture : ImGuiFixture
{
    PluginSystemFixture()
    {
        using namespace Slic3r::Biz;
        PlatformServices().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        PlatformServices().set_job_manager(
            std::make_unique<Platform::JobManager::JobManager>(dispatcher)
        );
        Slic3r::set_data_dir(Tests::get_datadir().string());
        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
    }

    ~PluginSystemFixture()
    {
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();
        PlatformServices().set_app_instance_message_handler(nullptr);
        PlatformServices().set_job_manager(nullptr);
    }

    static Biz::Platform::PlatformServices& PlatformServices()
    {
        return Biz::Platform::PlatformServices::instance();
    }

    App::Platform::StdMainThreadDispatcher dispatcher;
    App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Domain::Workbench workbench;
    std::unique_ptr<Biz::ProjectInteractor> project_interactor;
};
} // namespace

TEST_CASE_METHOD(
    PluginSystemFixture,
    "Plugin system does not list the installed fonts at startup",
    "[plugin][fonts]"
)
{
    const Tests::TestTempDir plugins_dir;
    CountingFontManager font_manager;
    App::Lua::PluginSystem
        plugin_system({{plugins_dir.path().string(), true}}, *project_interactor, font_manager);
    // The application creates the dialog of the plugins at startup too.
    plugin_system.init_dialog();

    CHECK(font_manager.font_listings == 0);
}
