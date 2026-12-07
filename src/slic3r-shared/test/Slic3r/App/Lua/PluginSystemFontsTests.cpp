#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Lua/PluginDialog.hpp"
#include "Slic3r/App/Lua/PluginSystem.hpp"
#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/Emboss/Emboss.hpp"
#include "Slic3r/Biz/Emboss/IFontManager.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"
#include "Slic3r/App/Yoga/ImGuiFixture.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/YogaComponentFixture.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>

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
        ++font_listings;
        return m_fonts;
    }

    int font_listings = 0;

private:
    Domain::FontList m_fonts{Domain::FontDescriptor{
        .name = "Default font",
        .path = std::string(TEST_RESOURCES_DIR) + "/fonts/NotoSans-Regular.ttf",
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

namespace {
App::Lua::PluginMeta font_plugin(std::optional<App::Lua::PluginParamValue> default_font)
{
    return App::Lua::PluginMeta{
        .id     = "font-plugin",
        .params = {App::Lua::PluginParamDef{
            .name          = "font",
            .label         = "Font",
            .type          = "font",
            .default_value = std::move(default_font)
        }}
    };
}

Domain::FontDescriptor file_font(const std::string& name)
{
    return Domain::FontDescriptor{
        .name = name,
        .path = name + ".ttf",
        .type = Domain::FontDescriptor::Type::file_path
    };
}

// The Run button of the plugin dialog.
App::Yoga::LayoutButton* find_run_button(const App::Yoga::Item& item)
{
    if (auto* button = dynamic_cast<const App::Yoga::LayoutButton*>(&item);
        button != nullptr && button->label() == "Run")
        return const_cast<App::Yoga::LayoutButton*>(button);
    // Children which are not items are null.
    for (const App::Yoga::Item* child : item.items())
        if (App::Yoga::LayoutButton* button = child ? find_run_button(*child) : nullptr)
            return button;
    return nullptr;
}

// The dialog is driven through its items, without rendering it.
struct PluginDialogFixture : YogaComponentFixture
{
    App::Yoga::LayoutButton& run_button(const App::Lua::PluginDialog& dialog)
    {
        App::Yoga::LayoutButton* button = find_run_button(*dialog.content_item());
        REQUIRE(button != nullptr);
        return *button;
    }
};
} // namespace

TEST_CASE_METHOD(
    PluginDialogFixture,
    "Plugin dialog selects an installed font when the font it names is uninstalled",
    "[plugin][fonts]"
)
{
    const Domain::FontDescriptor installed = file_font("Installed font");
    const Domain::FontDescriptor other     = file_font("Other font");
    std::optional<App::Lua::PluginParamValueMap> run_values;
    auto* dialog = window->emplace_back<App::Lua::PluginDialog>(
        [&run_values](const App::Lua::PluginMeta&, const App::Lua::PluginParamValueMap& values)
        { run_values = values; },
        [&]() { return std::make_pair(Domain::FontList{other, installed}, installed.path); }
    );

    App::Lua::PluginParamValueMap last_values;
    // The default font of the application, unless the plugin names an installed one.
    Domain::FontDescriptor expected = installed;
    SECTION("default of the plugin")
    {
        REQUIRE_NOTHROW(dialog->show_plugin(font_plugin(std::string("Uninstalled font")), {}));
    }
    SECTION("value of the last run")
    {
        last_values["font"] = file_font("Uninstalled font");
        REQUIRE_NOTHROW(dialog->show_plugin(font_plugin(std::nullopt), last_values));
    }
    SECTION("value of the last run, installed default of the plugin")
    {
        last_values["font"] = file_font("Uninstalled font");
        REQUIRE_NOTHROW(dialog->show_plugin(font_plugin(std::string("Other font")), last_values));
        expected = other;
    }

    App::Yoga::LayoutButton& run = run_button(*dialog);
    REQUIRE(run.enabled());
    run.callbacks().action();
    REQUIRE(run_values.has_value());
    CHECK(std::get<Domain::FontDescriptor>(run_values->at("font")) == expected);
}

TEST_CASE_METHOD(
    PluginDialogFixture,
    "Plugin dialog with a font parameter and no installed font",
    "[plugin][fonts]"
)
{
    bool ran     = false;
    auto* dialog = window->emplace_back<App::Lua::PluginDialog>(
        [&ran](const App::Lua::PluginMeta&, const App::Lua::PluginParamValueMap&) { ran = true; },
        []() { return std::make_pair(Domain::FontList{}, std::string("Default font.ttf")); }
    );
    REQUIRE_NOTHROW(dialog->show_plugin(font_plugin(std::string("Default font")), {}));

    // Nothing can be selected, so the plugin can not run.
    CHECK_FALSE(run_button(*dialog).enabled());
    CHECK_FALSE(ran);
}

TEST_CASE_METHOD(
    PluginSystemFixture,
    "Plugin system lists the installed fonts only for a plugin that uses them",
    "[plugin][fonts]"
)
{
    const Tests::TestTempDir plugins_dir;
    const boost::filesystem::path bundle_dir = plugins_dir.path() / "com.test.fonts";
    boost::filesystem::create_directories(bundle_dir);
    const auto write_file = [](const boost::filesystem::path& path, const std::string& content)
    {
        boost::nowide::ofstream file(path.string());
        file << content;
    };
    write_file(
        bundle_dir / "manifest.json",
        R"({"id":"com.test.fonts","version":"1.0.0","author":"tester","name":"Fonts",)"
        R"("license":"MIT","min_slicer_version":"3.0.0-alpha0","plugin_api_version":"1.0.0",)"
        R"("required_apis":{"project.plugin":"1.0.0"}})"
    );
    write_file(
        bundle_dir / "plain.lua",
        R"(info = {id = "plain", type = "project.plugin", title = "Plain", menu = "Test/Plain"}
function execute(opts) end
)"
    );
    write_file(
        bundle_dir / "font.lua",
        R"(info = {id = "font", type = "project.plugin", title = "Font", menu = "Test/Font"}
function execute(opts)
    assert(api.get_default_font() ~= nil)
    api.project:add_object({mesh = api.make_torus(10, 2)})
end
)"
    );

    CountingFontManager font_manager;
    App::Lua::PluginSystem
        plugin_system({{plugins_dir.path().string(), true}}, *project_interactor, font_manager);
    plugin_system.rescan();
    // The application inserts the dialog into its items.
    App::Yoga::Passthrough<App::Lua::PluginDialog>& dialog_owner = plugin_system.init_dialog();
    App::Lua::PluginDialog* dialog                               = dialog_owner.get();
    root.insert(dialog_owner.release(), root.items().size());
    // A plugin run changes the selected project.
    project_interactor->preset_interactor().load_preset_bundle(
        Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
    );
    project_interactor->new_project();
    const auto run                 = [dialog, &plugin_system](const std::string& id)
    {
        plugin_system.execute_plugin(id);
        App::Yoga::LayoutButton* run_button = find_run_button(*dialog->content_item());
        REQUIRE(run_button != nullptr);
        run_button->callbacks().action();
    };

    run("com.test.fonts.plain");
    CHECK(font_manager.font_listings == 0);

    const auto object_count = [this]()
    { return project_interactor->selected_project().model().objects.size(); };
    REQUIRE(object_count() == 0);
    run("com.test.fonts.font");
    CHECK(font_manager.font_listings > 0);
    // The script ran to its end: the object it adds is in the project.
    CHECK(object_count() == 1);
}
