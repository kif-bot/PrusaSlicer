#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/BackupStore.hpp"
#include "Slic3r/Biz/IBackupStoreListener.hpp"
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

#include <chrono>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = boost::filesystem;

using Slic3r::Biz::BackupStore;
using Slic3r::Biz::ProjectInteractor;
using Slic3r::Biz::Platform::PlatformServices;
using Slic3r::Biz::Platform::JobManager::JobManager;
using Slic3r::Domain::SelectionId;

namespace {

/**
 * @brief A project interactor whose project backups go to a temporary data directory.
 */
struct BackupStoreFixture
{
    BackupStoreFixture() : m_previous_data_dir(Slic3r::data_dir())
    {
        using namespace Slic3r::Biz;

        boost::nowide::nowide_filesystem();
        PlatformServices::instance().set_secret_store(std::make_unique<SecretStoreDummy>());
        PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );
        PlatformServices::instance().set_job_manager(std::make_unique<JobManager>(dispatcher));
        Slic3r::set_data_dir((temp.path() / "data").string());
    }

    ~BackupStoreFixture()
    {
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();

        PlatformServices::instance().set_app_instance_message_handler(nullptr);
        PlatformServices::instance().set_job_manager(nullptr);
        Slic3r::set_data_dir(m_previous_data_dir);
    }

    void create_project_interactor()
    {
        project_interactor =
            std::make_unique<ProjectInteractor>(workbench, dispatcher, thumbnail_image_generator);
        project_interactor->preset_interactor().load_preset_bundle(
            Slic3r::Biz::Preset::IO::BundlePaths::make_test_runtime(Tests::get_datadir())
        );
        project_interactor->new_project();
    }

    BackupStore& backup_store()
    {
        return project_interactor->backup_store();
    }

    Slic3r::Domain::Project& selected_project()
    {
        return workbench.project(project_interactor->selected_project_id());
    }

    fs::path backup_dir() const
    {
        return fs::path(Slic3r::data_dir()) / "backup_projects";
    }

    /**
     * @brief Runs the main thread until the backup job is finished.
     */
    void wait_for_backup()
    {
        const std::chrono::steady_clock::time_point deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < deadline) {
            const bool dispatched = dispatcher.dispatch_enqueued();
            if (!dispatched && !PlatformServices::instance().job_manager().has_job("BackupJob")) {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        FAIL("The backup job did not finish.");
    }

    std::vector<fs::path> backup_files() const
    {
        std::vector<fs::path> files;
        for (const fs::directory_entry& entry : fs::directory_iterator(backup_dir())) {
            if (entry.path().extension() == ".3mf") {
                files.push_back(entry.path());
            }
        }
        return files;
    }

    Tests::TestTempDir temp;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    std::unique_ptr<ProjectInteractor> project_interactor;

private:
    std::string m_previous_data_dir;
};

struct RestoreListener final : public Slic3r::Biz::IBackupStoreListener
{
    void on_project_restore_completed() override
    {
        completed = true;
    }

    bool completed{false};
};

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void make_unstorable(Slic3r::Domain::Model& model)
{
    // An embossed text which is not valid UTF-8 cannot be stored into the project file. No path
    // conversion touches it, so the store fails on every platform.
    model.objects.front()->volumes.front()->text_configuration =
        Slic3r::Domain::TextConfiguration{{}, "text-\xff"};
}

} // namespace

TEST_CASE_METHOD(
    BackupStoreFixture,
    "A failed project backup does not end the application and later backups still run",
    "[BackupStore]"
)
{
    create_project_interactor();
    const SelectionId project_id = project_interactor->selected_project_id();
    selected_project().model()   = Slic3r::Test::generate_cubes(1, 1);
    make_unstorable(selected_project().model());

    backup_store().invalidate_backup(project_id);
    CHECK_NOTHROW(wait_for_backup());
    CHECK(backup_files().empty());

    selected_project().model().objects.front()->volumes.front()->text_configuration.reset();
    backup_store().invalidate_backup(project_id);
    CHECK_NOTHROW(wait_for_backup());
    CHECK(backup_files().size() == 1);
}

TEST_CASE_METHOD(
    BackupStoreFixture,
    "Project backups without a backup folder do not end the application",
    "[BackupStore]"
)
{
    // The data directory is a file, so the backup folder cannot be created in it.
    write_file(temp.path() / "data", "not a directory");

    REQUIRE_NOTHROW(create_project_interactor());

    backup_store().invalidate_backup(project_interactor->selected_project_id());
    CHECK_NOTHROW(wait_for_backup());
    // As at exit: the queue is closed before the project interactor is destroyed.
    CHECK_NOTHROW(dispatcher.close());
    CHECK_NOTHROW(project_interactor.reset());
}

TEST_CASE_METHOD(
    BackupStoreFixture,
    "Closing with a damaged backup folder does not end the application",
    "[BackupStore]"
)
{
    create_project_interactor();
    // The folder was replaced while the application ran, it cannot be listed any more.
    fs::remove_all(backup_dir());
    write_file(backup_dir(), "not a directory");

    // As at exit: the queue is closed before the project interactor is destroyed.
    CHECK_NOTHROW(dispatcher.close());
    CHECK_NOTHROW(project_interactor.reset());
}

TEST_CASE_METHOD(
    BackupStoreFixture,
    "A crashed project which cannot be discarded does not end the application",
    "[BackupStore]"
)
{
    create_project_interactor();
    // A non-empty folder cannot be removed as a file.
    const fs::path crashed = backup_dir() / "crashed_project.3mf";
    fs::create_directories(crashed / "content");

    RestoreListener listener;
    backup_store().add_listener<Slic3r::Biz::IBackupStoreListener>(&listener);
    CHECK_NOTHROW(backup_store().restore_backups({{crashed, false}}));
    backup_store().remove_listener<Slic3r::Biz::IBackupStoreListener>(&listener);

    CHECK(listener.completed);
}

TEST_CASE_METHOD(
    BackupStoreFixture,
    "A failed project backup keeps the previous backup and runs the backup queued meanwhile",
    "[BackupStore]"
)
{
    create_project_interactor();
    const SelectionId project_id = project_interactor->selected_project_id();
    selected_project().model()   = Slic3r::Test::generate_cubes(1, 1);
    backup_store().invalidate_backup(project_id);
    wait_for_backup();
    REQUIRE(backup_files().size() == 1);
    const fs::path backup          = backup_files().front();
    const std::string first_backup = read_file(backup);

    make_unstorable(selected_project().model());
    backup_store().invalidate_backup(project_id);
    CHECK_NOTHROW(wait_for_backup());
    REQUIRE(backup_files().size() == 1);
    CHECK(read_file(backup) == first_backup);

    // The failing backup runs while the project changes again, the change waits for it.
    backup_store().invalidate_backup(project_id);
    selected_project().model() = Slic3r::Test::generate_cubes(2, 1);
    backup_store().invalidate_backup(project_id);
    CHECK_NOTHROW(wait_for_backup());
    REQUIRE(backup_files().size() == 1);
    CHECK(read_file(backup_files().front()) != first_backup);
}

#ifndef _WIN32
TEST_CASE_METHOD(
    BackupStoreFixture,
    "A recovered project whose backup cannot be removed does not end the application",
    "[BackupStore]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser can remove files from a read-only folder.");
    }
    create_project_interactor();
    const SelectionId project_id = project_interactor->selected_project_id();
    selected_project().model()   = Slic3r::Test::generate_cubes(1, 1);
    backup_store().invalidate_backup(project_id);
    wait_for_backup();
    REQUIRE(backup_files().size() == 1);
    const fs::path backup = backup_files().front();

    fs::permissions(backup_dir(), fs::owner_read | fs::owner_exe);
    const size_t project_count = workbench.projects().size();
    CHECK_NOTHROW(backup_store().restore_backups({{backup, true}}));

    // Runs the main thread until the backup is loaded, then the backup is removed.
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    bool loaded = false;
    while (!loaded && std::chrono::steady_clock::now() < deadline) {
        CHECK_NOTHROW(dispatcher.dispatch_enqueued());
        loaded = workbench.projects().size() > project_count;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    fs::permissions(backup_dir(), fs::owner_all);

    CHECK(loaded);
    // It is offered again at the next start.
    CHECK(fs::exists(backup));
}
#endif
