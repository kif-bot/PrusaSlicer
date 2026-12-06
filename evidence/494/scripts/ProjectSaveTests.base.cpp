// Base-compatible variant of ProjectSaveTests.cpp for the "before" run (the base has no
// ProjectSaveResult, a failed save throws there).
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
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

#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace fs = boost::filesystem;

using Slic3r::Biz::IProjectsChangedListener;
using Slic3r::Biz::ProjectInteractor;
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

} // namespace

TEST_CASE_METHOD(
    ProjectSaveFixture,
    "A failed project save keeps the project as it was and reports why",
    "[ProjectInteractor]"
)
{
    const SelectionId project_id = project_interactor->selected_project_id();
    const fs::path saved_path    = temp.path() / "saved.3mf";
    project_interactor->save_project(project_id, saved_path, {});
    const size_t saved_version = selected_project().metadata().version;
    events.saved.clear();

    // The folder does not exist.
    // Base variant: the base reports the failure by throwing.
    CHECK_THROWS(project_interactor->save_project(project_id, temp.path() / "missing" / "x.3mf", {}));

    CHECK(selected_project().metadata().version == saved_version);
    CHECK(selected_project().loaded_file_path() == saved_path);
    CHECK(selected_project().file_name() == "saved");
    CHECK(events.saved.empty());
}

TEST_CASE_METHOD(
    ProjectSaveFixture,
    "A project which cannot be stored keeps the previous file",
    "[ProjectInteractor]"
)
{
    selected_project().model() = Slic3r::Test::generate_cubes(1, 1);
    // A source file name which is not valid UTF-8 cannot be stored into the project file.
    selected_project().model().objects.front()->volumes.front()->source.input_file = "part-\xff.stl";
    const fs::path path                              = temp.path() / "project.3mf";
    write_file(path, "previous project");

    // Base variant: the base reports the failure by throwing.
    CHECK_THROWS(project_interactor->save_project(project_interactor->selected_project_id(), path, {}));
    CHECK(read_file(path) == "previous project");
    CHECK(selected_project().loaded_file_path().empty());
    // Only the previous file and the data directory, no temporary file is left.
    CHECK(std::distance(fs::directory_iterator(temp.path()), fs::directory_iterator()) == 2);
}
