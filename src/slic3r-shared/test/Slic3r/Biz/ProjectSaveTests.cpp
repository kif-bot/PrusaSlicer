#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/IProjectsChangedListener.hpp"
#include "Slic3r/Biz/Platform/JobManager/JobManager.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Biz/Slicing/TestUtils.hpp"

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"

#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fs = boost::filesystem;

using Slic3r::Biz::IProjectsChangedListener;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::ProjectSaveResult;
using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::JobManager;
using Slic3r::Domain::SelectionId;

namespace {

struct ProjectSaveFixture
{
    ProjectSaveFixture() : m_previous_data_dir(Slic3r::data_dir())
    {
        using namespace Slic3r::Biz;

        boost::nowide::nowide_filesystem();
        PlatformServices::instance().set_secret_store(std::make_unique<SecretStoreDummy>());
        PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        PlatformServices::instance().set_job_manager(std::make_unique<JobManager>(dispatcher));
        // Saving a project removes its backup, which is in the data directory.
        Slic3r::set_data_dir((temp.path() / "data").string());

        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
        project_interactor->preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor->new_project();
        project_interactor->add_listener<IProjectsChangedListener>(&events);
    }

    ~ProjectSaveFixture()
    {
        project_interactor->remove_listener<IProjectsChangedListener>(&events);
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();

        PlatformServices::instance().set_app_instance_message_handler(nullptr);
        PlatformServices::instance().set_job_manager(nullptr);
        Slic3r::set_data_dir(m_previous_data_dir);
    }

    Slic3r::Domain::Project& selected_project()
    {
        return workbench.project(project_interactor->selected_project_id());
    }

    struct Events final : public IProjectsChangedListener
    {
        void on_project_saved(const SelectionId project_id) override
        {
            saved.push_back(project_id);
        }

        void on_project_save_failed(const SelectionId project_id, const std::string& error) override
        {
            failed.emplace_back(project_id, error);
        }

        std::vector<SelectionId> saved;
        std::vector<std::pair<SelectionId, std::string>> failed;
    };

    Tests::TestTempDir temp;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    std::unique_ptr<ProjectInteractor> project_interactor;
    Events events;

private:
    std::string m_previous_data_dir;
};

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

/**
 * @brief Answers "No" to every question, as the user who does not store the SVG files.
 */
struct DecliningDialogProvider final : Slic3r::Biz::IMessageDialogProvider
{
    void show_yesno_dialog(
        const std::string&,
        const std::string&,
        const YesNoCallback& callback
    ) override
    {
        ++questions;
        callback(false);
    }

    void show_rich_yesno_dialog(
        const std::string&,
        const std::string&,
        const std::string&,
        const YesNoCallback& callback,
        const CheckBoxCheckedCallback&
    ) override
    {
        ++questions;
        callback(false);
    }

    void show_yesnocancel_dialog(
        const std::string&,
        const std::string&,
        const Button&,
        const Button& no,
        const Button&
    ) override
    {
        ++questions;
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

    int questions{0};
};

} // namespace

TEST_CASE_METHOD(
    ProjectSaveFixture,
    "A failed project save keeps the project as it was and reports why",
    "[ProjectInteractor]"
)
{
    const SelectionId project_id = project_interactor->selected_project_id();
    const fs::path saved_path    = temp.path() / "saved.3mf";
    REQUIRE(project_interactor->save_project(project_id, saved_path, {}).saved);
    const size_t saved_version = selected_project().metadata().version;
    events.saved.clear();

    // The folder does not exist.
    ProjectSaveResult result;
    REQUIRE_NOTHROW(
        result = project_interactor->save_project(project_id, temp.path() / "missing" / "x.3mf", {})
    );

    CHECK_FALSE(result.saved);
    CHECK_FALSE(result.error.empty());
    CHECK(selected_project().metadata().version == saved_version);
    CHECK(selected_project().loaded_file_path() == saved_path);
    CHECK(selected_project().file_name() == "saved");
    CHECK(events.saved.empty());
    REQUIRE(events.failed.size() == 1);
    CHECK(events.failed.front().first == project_id);
    CHECK(events.failed.front().second == result.error);
}

TEST_CASE_METHOD(
    ProjectSaveFixture,
    "A project which cannot be stored keeps the previous file",
    "[ProjectInteractor]"
)
{
    selected_project().model() = Slic3r::Test::generate_cubes(1, 1);
    // An embossed text which is not valid UTF-8 cannot be stored into the project file. No path
    // conversion touches it, so the store fails on every platform.
    selected_project().model().objects.front()->volumes.front()->text_configuration =
        Slic3r::Domain::TextConfiguration{{}, "text-\xff"};
    const fs::path path                              = temp.path() / "project.3mf";
    write_file(path, "previous project");

    ProjectSaveResult result;
    REQUIRE_NOTHROW(
        result =
            project_interactor->save_project(project_interactor->selected_project_id(), path, {})
    );

    CHECK_FALSE(result.saved);
    CHECK_FALSE(result.error.empty());
    CHECK(read_file(path) == "previous project");
    CHECK(selected_project().loaded_file_path().empty());
    CHECK(events.failed.size() == 1);
    // Only the previous file and the data directory, no temporary file is left.
    CHECK(std::distance(fs::directory_iterator(temp.path()), fs::directory_iterator()) == 2);
}

TEST_CASE_METHOD(
    ProjectSaveFixture,
    "A failed project save keeps the SVG files unpublished",
    "[ProjectInteractor]"
)
{
    DecliningDialogProvider dialogs;
    const bool asked = GENERATE(false, true);
    if (asked) {
        // The answer "No" turns the volume into a regular one before the save fails.
        project_interactor->set_dialog_provider(&dialogs);
    }
    selected_project().model() = Slic3r::Test::generate_cubes(1, 1);
    Slic3r::Domain::EmbossShape shape;
    shape.svg_file       = Slic3r::Domain::EmbossShape::SvgFile{};
    shape.svg_file->path = (temp.path() / "shape.svg").string();
    Slic3r::Domain::ModelVolume& volume =
        *selected_project().model().objects.front()->volumes.front();
    volume.emboss_shape = shape;

    // The folder does not exist.
    const ProjectSaveResult result = project_interactor->save_project(
        project_interactor->selected_project_id(),
        temp.path() / "missing" / "x.3mf",
        {}
    );

    CHECK_FALSE(result.saved);
    REQUIRE(volume.emboss_shape.has_value());
    REQUIRE(volume.emboss_shape->svg_file.has_value());
    // The next save asks again whether to store the SVG file.
    CHECK(volume.emboss_shape->svg_file->path_in_3mf.empty());
    CHECK(volume.emboss_shape->svg_file->path == shape.svg_file->path);
    CHECK(dialogs.questions == (asked ? 1 : 0));
    project_interactor->set_dialog_provider(nullptr);
}
