#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/ThumbnailImageGenerator.hpp"
#include "Slic3r/App/Platform/StdMainThreadDispatcher.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp"
#include "Slic3r/Biz/FileOpen/FileOpeningInteractor.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"
#include "Slic3r/Biz/Preset/IO/BundlePaths.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/SecretStoreDummy.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/Workbench.hpp"
#include "Slic3r/TestUtils/DispatchUtils.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include "ArchiveTestUtils.hpp"

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/filesystem.hpp>

#include <algorithm>
#include <fstream>
#include <memory>
#include <optional>
#include <string>

#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"
#include "Slic3r/Biz/Algorithms/StringUtils.hpp"
#include "Slic3r/Biz/Platform/IAppInstanceMessageContentListener.hpp"
#include "Slic3r/Biz/Platform/ISingleInstanceChecker.hpp"
#include <nlohmann/json.hpp>

using namespace Slic3r::Biz::FileOpen;
using Slic3r::Biz::FileOpen::Tests::make_stl_bytes;
using Slic3r::Biz::FileOpen::Tests::read_file;
using Slic3r::Biz::FileOpen::Tests::write_file;
using Slic3r::Biz::FileOpen::Tests::write_zip;
namespace fs = boost::filesystem;

namespace {

struct FakeEventListener : IFileOpenEventListener
{
    std::size_t skipped = 0;
    std::vector<std::string> failures;
    std::vector<std::vector<fs::path>> postponed;
    std::vector<fs::path> unsupported;

    void on_unsupported_files_skipped(const std::vector<fs::path>& files) override
    {
        unsupported.insert(unsupported.end(), files.begin(), files.end());
    }

    void on_archive_files_skipped(std::size_t count) override
    {
        skipped += count;
    }

    void on_archive_open_failed(const std::string& message) override
    {
        failures.push_back(message);
    }

    void on_archive_postponed(const std::vector<fs::path>& archives, OpenFilesOptions) override
    {
        postponed.push_back(archives);
    }
};

struct FileOpeningInteractorFixture
{
    ::Tests::TestTempDir temp;
    Slic3r::App::Platform::StdMainThreadDispatcher dispatcher;
    Slic3r::App::Plater::ThumbnailImageGenerator thumbnail_image_generator;
    Slic3r::Domain::Workbench workbench;
    ::Tests::JobManagerScope job_manager_scope{dispatcher};
    FakeEventListener events;
    std::unique_ptr<Slic3r::Biz::ProjectInteractor> project_interactor;

    FileOpeningInteractorFixture()
    {
        using namespace Slic3r::Biz;

        boost::nowide::nowide_filesystem();
        Slic3r::set_data_dir(::Tests::get_datadir().string());
        Slic3r::set_temp_dir(temp.path());
        Platform::PlatformServices::instance().set_secret_store(std::make_unique<SecretStoreDummy>());
        Platform::PlatformServices::instance().set_app_instance_message_handler(
            AppInstance::create_app_instance_message_handler(dispatcher)
        );

        project_interactor = std::make_unique<ProjectInteractor>(
            workbench,
            dispatcher,
            thumbnail_image_generator
        );
        project_interactor->preset_interactor().load_preset_bundle(
            Preset::IO::BundlePaths::make_test_runtime(::Tests::get_datadir())
        );
        project_interactor->set_undo_provider(std::make_unique<NoopUndoProvider>());
        project_interactor->new_project();
        opener().add_listener<IFileOpenEventListener>(&events);
    }

    ~FileOpeningInteractorFixture()
    {
        // Queue must be clear before ProjectInteractor can be destroyed.
        dispatcher.close();
        project_interactor.reset();
        Slic3r::Biz::Platform::PlatformServices::instance().set_app_instance_message_handler(nullptr);
        Slic3r::set_temp_dir({});
    }

    FileOpeningInteractor& opener()
    {
        return project_interactor->file_opening_interactor();
    }

    Slic3r::Domain::Project& selected_project()
    {
        return project_interactor->selected_project();
    }

    const std::vector<Slic3r::Domain::ModelObject*>& selected_objects()
    {
        return selected_project().model().objects;
    }

    /**
     * @brief Saves a project with one model through the current writer, legacy test 3MFs don't load cleanly.
     */
    fs::path project_file(const std::string& name)
    {
        const fs::path file = temp.path() / name;
        Slic3r::Domain::Project project;
        project.config_containers().emplace_back(std::make_unique<Slic3r::Domain::ConfigContainer>());
        project_interactor->preset_interactor().initialize_config_container_with_default(
            *project.config_containers().front()
        );
        Slic3r::Domain::ModelObject* object = project.model().add_object();
        object->name = "cube";
        Slic3r::Biz::Algorithms::ModelObject::add_volume(
            object,
            Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10.0, 10.0, 10.0)
        );
        object->volumes.front()->name = object->name;
        object->add_instance();
        Slic3r::store_3mf(file.string(), project);
        return file;
    }

    fs::path stl_file(const std::string& name)
    {
        const fs::path file = temp.path() / name;
        write_file(file, make_stl_bytes());
        return file;
    }

    template <typename Predicate>
    bool wait_until(Predicate predicate)
    {
        return ::Tests::dispatch_until(dispatcher, predicate);
    }

    /**
     * @return 0 also when the project doesn't exist.
     */
    std::size_t object_count(Slic3r::Domain::SelectionId project_id) const
    {
        const auto it = workbench.projects().find(project_id);
        return it == workbench.projects().end() ? 0 : it->second.model().objects.size();
    }

    std::size_t extraction_count() const
    {
        std::size_t count = 0;
        for (const fs::directory_entry& entry : fs::directory_iterator(temp.path())) {
            if (entry.path().filename().string().starts_with("PrusaSlicer-archive-")) {
                ++count;
            }
        }
        return count;
    }
};

} // namespace

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor opens a single 3mf as a project", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path file = project_file("project.3mf");
    opener().open({file});
    REQUIRE(wait_until([&] { return workbench.projects().size() == 2; }));
    CHECK(selected_project().loaded_file_path() == file);
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor new_project lets a project replace the empty one", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path file = project_file("project.3mf");
    opener().open({file}, {.new_project = true});
    REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
    CHECK(workbench.projects().size() == 1);
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor imports models", "[FileOpen][FileOpeningInteractor]")
{
    SECTION("3mf as geometry") {
        const fs::path file = project_file("project.3mf");
        opener().open({file}, {.as_geometry = true});
        REQUIRE(wait_until([&] { return !selected_objects().empty(); }));
        CHECK(workbench.projects().size() == 1);
        CHECK(selected_project().loaded_file_path().empty());
        CHECK_FALSE(selected_objects().empty());
    }
    SECTION("several files, 3mf included") {
        const fs::path file = project_file("project.3mf");
        const fs::path stl  = stl_file("part.stl");
        opener().open({file, stl}, {.new_project = true});
        REQUIRE(wait_until([&] { return selected_objects().size() >= 2; }));
        CHECK(workbench.projects().size() == 1);
        const auto& objects = selected_objects();
        CHECK(objects.size() >= 2);
        CHECK(std::any_of(objects.begin(), objects.end(), [&stl](const Slic3r::Domain::ModelObject* object) {
            return fs::path(object->input_file) == stl;
        }));
    }
    SECTION("to a new project when the selected one is not empty") {
        opener().open({stl_file("part.stl")});
        REQUIRE(wait_until([&] { return selected_objects().size() == 1; }));
        opener().open({stl_file("part2.stl")}, {.new_project = true});
        CHECK(workbench.projects().size() == 2);
        CHECK(wait_until([&] { return selected_objects().size() == 1; }));
    }
    SECTION("to a new project when models are still read into the selected one") {
        const Slic3r::Domain::SelectionId loading_project_id{project_interactor->selected_project_id()};
        opener().open({stl_file("part.stl")});
        opener().open({stl_file("part2.stl")}, {.new_project = true});
        CHECK(workbench.projects().size() == 2);
        REQUIRE(wait_until([&] {
            return object_count(loading_project_id) == 1 && selected_objects().size() == 1;
        }));
    }
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor new_project keeps a project which models are read into", "[FileOpen][FileOpeningInteractor]")
{
    const Slic3r::Domain::SelectionId loading_project_id{project_interactor->selected_project_id()};
    opener().open({stl_file("part.stl")});
    opener().open({project_file("project.3mf")}, {.new_project = true});
    REQUIRE(wait_until([&] {
        return workbench.projects().size() == 2 && object_count(loading_project_id) == 1;
    }));
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor imports models from an archive", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path archive = write_zip(
        temp.path() / "models.zip",
        {{"a.stl", make_stl_bytes()}, {"readme.txt", "text"}}
    );

    opener().open({archive});
    REQUIRE(wait_until([&] { return !selected_objects().empty(); }));
    REQUIRE(selected_objects().size() == 1);
    CHECK(selected_objects().front()->input_file.empty()); // extracted files are temporary
    CHECK(events.skipped == 1);
    CHECK(workbench.projects().size() == 1);
    REQUIRE(wait_until([&] { return extraction_count() == 0; }));
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor opens a 3mf from an archive as a project", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path archive = write_zip(
        temp.path() / "single.zip",
        {{"project.3mf", read_file(project_file("source.3mf"))}}
    );

    opener().open({archive});
    REQUIRE(wait_until([&] { return workbench.projects().size() == 2; }));
    CHECK(selected_project().loaded_file_path().empty());
    CHECK(selected_project().file_name() == "project");
    CHECK_FALSE(project_interactor->backup_store().is_project_unsaved(project_interactor->selected_project_id()));
    REQUIRE(wait_until([&] { return extraction_count() == 0; }));
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor opens projects from an archive after models", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path archive = write_zip(
        temp.path() / "mixed.zip",
        {{"project.3mf", read_file(project_file("source.3mf"))},
         {"part.stl", make_stl_bytes()}}
    );

    SECTION("as project") {
        opener().open({archive}, {.new_project = true});
        REQUIRE(wait_until([&] { return workbench.projects().size() == 2; }));
        CHECK(selected_project().loaded_file_path().empty());
        CHECK(selected_project().file_name() == "project");
        // The model went to the project which was selected before the project from the archive.
        std::size_t imported = 0;
        for (const auto& [id, project] : workbench.projects()) {
            if (id != project_interactor->selected_project_id()) {
                imported = project.model().objects.size();
            }
        }
        CHECK(imported == 1);
        REQUIRE(wait_until([&] { return extraction_count() == 0; }));
    }
    SECTION("as geometry") {
        opener().open({archive}, {.as_geometry = true});
        REQUIRE(wait_until([&] { return selected_objects().size() >= 2; }));
        CHECK(workbench.projects().size() == 1);
        REQUIRE(wait_until([&] { return extraction_count() == 0; }));
    }
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor lets the dialog choose from an archive", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path archive = write_zip(
        temp.path() / "models.zip",
        {{"a.stl", make_stl_bytes()}, {"b.stl", make_stl_bytes()}}
    );

    SECTION("dialog shown") {
        std::vector<ArchiveFile> offered;
        ArchiveSelectionDone done;
        opener().set_archive_dialog([&](std::vector<ArchiveFile> files, OpenFilesOptions, ArchiveSelectionDone d) {
            offered = std::move(files);
            done    = std::move(d);
            return true;
        });

        opener().open({archive});
        REQUIRE(wait_until([&] { return static_cast<bool>(done); }));
        CHECK(offered.size() == 2);
        CHECK(selected_objects().empty());

        done(ArchiveSelection{.models = {offered[1].path}});
        REQUIRE(wait_until([&] { return selected_objects().size() == 1; }));
        CHECK(wait_until([&] { return !fs::exists(offered[0].path.parent_path()); }));
    }
    SECTION("dialog cancelled") {
        std::vector<ArchiveFile> offered;
        ArchiveSelectionDone done;
        opener().set_archive_dialog([&](std::vector<ArchiveFile> files, OpenFilesOptions, ArchiveSelectionDone d) {
            offered = std::move(files);
            done    = std::move(d);
            return true;
        });

        opener().open({archive});
        REQUIRE(wait_until([&] { return static_cast<bool>(done); }));
        REQUIRE(fs::exists(offered[0].path));

        done(std::nullopt);
        CHECK(selected_objects().empty());
        CHECK_FALSE(fs::exists(offered[0].path.parent_path()));
    }
    SECTION("dialog can't be shown") {
        opener().set_archive_dialog([](std::vector<ArchiveFile>, OpenFilesOptions, ArchiveSelectionDone) {
            return false;
        });

        opener().open({archive});
        REQUIRE(wait_until([&] { return !events.postponed.empty(); }));
        CHECK(selected_objects().empty());
        REQUIRE(events.postponed.size() == 1);
        CHECK(events.postponed[0] == std::vector<fs::path>{archive});
        CHECK(extraction_count() == 0);
    }
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "FileOpeningInteractor reports an archive with nothing to open", "[FileOpen][FileOpeningInteractor]")
{
    const fs::path archive = write_zip(temp.path() / "text.zip", {{"readme.txt", "text"}});

    opener().open({archive});
    REQUIRE(wait_until([&] { return !events.failures.empty(); }));
    CHECK(selected_objects().empty());
    CHECK(events.failures.size() == 1);
    CHECK(extraction_count() == 0);
}

TEST_CASE("split_openable_files keeps the files open() can open", "[FileOpen]")
{
    const OpenableFiles files = split_openable_files({
        "a.stl",
        "B.STL",
        "c.3mf",
        "D.3MF",
        "e.obj",
        "f.Step",
        "g.stp",
        "h.svg",
        "i.zip",
        "print.gcode",
        "print.bgcode",
        "notes.txt",
        "directory",
    });
    CHECK(
        files.openable
        == std::vector<fs::path>{
            "a.stl",
            "B.STL",
            "c.3mf",
            "D.3MF",
            "e.obj",
            "f.Step",
            "g.stp",
            "h.svg",
            "i.zip",
        }
    );
    CHECK(
        files.unsupported
        == std::vector<fs::path>{
            "print.gcode",
            "print.bgcode",
            "notes.txt",
            "directory",
        }
    );
}

TEST_CASE("paths_from_command_line makes paths absolute and leaves URLs out", "[FileOpen]")
{
    const fs::path absolute           = fs::current_path() / "absolute.3mf";
    const std::vector<fs::path> paths = paths_from_command_line({
        "model.stl",
        "prusaslicer://open?file=https%3A%2F%2Fexample.com%2Fmodel.stl",
        "PrusaSlicer://login?code=1",
        absolute.string(),
    });
    CHECK(paths == std::vector<fs::path>{fs::current_path() / "model.stl", absolute});
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external skips unsupported files",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const fs::path gcode = temp.path() / "print.gcode";
    write_file(gcode, "G28\n");

    SECTION("and opens the rest")
    {
        const fs::path stl = stl_file("PART.STL");
        CHECK(opener().open_external({gcode, stl}) == std::vector<fs::path>{stl});
        CHECK(events.unsupported == std::vector<fs::path>{gcode});
        REQUIRE(wait_until([&] { return selected_objects().size() == 1; }));
        CHECK(fs::path(selected_objects().front()->input_file) == stl);
    }
    SECTION("nothing to open")
    {
        CHECK(opener().open_external({gcode}).empty());
        CHECK(events.unsupported == std::vector<fs::path>{gcode});
        CHECK(workbench.projects().size() == 1);
        CHECK(project_interactor->selected_project_is_empty());
    }
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external opens a project in place of the empty one",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const fs::path file = project_file("project.3mf");
    CHECK(opener().open_external({file}) == std::vector<fs::path>{file});
    REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
    CHECK(workbench.projects().size() == 1);
    CHECK(events.unsupported.empty());
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external adds models to the selected project",
    "[FileOpen][FileOpeningInteractor]"
)
{
    opener().open_external({stl_file("part.stl")});
    REQUIRE(wait_until([&] { return selected_objects().size() == 1; }));

    SECTION("models")
    {
        opener().open_external({stl_file("part2.stl")});
        REQUIRE(wait_until([&] { return selected_objects().size() == 2; }));
        CHECK(workbench.projects().size() == 1);
    }
    SECTION("a project keeps the selected one")
    {
        const fs::path file = project_file("project.3mf");
        opener().open_external({file});
        REQUIRE(wait_until([&] { return workbench.projects().size() == 2; }));
        CHECK(selected_project().loaded_file_path() == file);
    }
}

// ---- E04 review round 1: the regression cases, written against the API of 66ee81e4e8 ----

namespace {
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

private:
    std::string m_previous;
};
} // namespace

TEST_CASE_METHOD(FileOpeningInteractorFixture, "R1 finding 1: open_external replaces only a disposable project", "[R1]")
{
    const DataDirScope data_dir_scope{temp.path()};
    const Slic3r::Domain::SelectionId original{project_interactor->selected_project_id()};
    const fs::path file = project_file("project.3mf");
    const auto exists = [this](Slic3r::Domain::SelectionId id) { return workbench.projects().contains(id); };

    SECTION("unsaved preset changes are kept")
    {
        project_interactor->backup_store().invalidate_backup(original);
        opener().open_external({file});
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(workbench.projects().size() == 2);
        CHECK(exists(original));
    }
    SECTION("changed while the project was loading")
    {
        opener().open_external({file});
        project_interactor->backup_store().invalidate_backup(original);
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(workbench.projects().size() == 2);
        CHECK(exists(original));
    }
    SECTION("the project it was opened from, not the one selected when it is loaded")
    {
        opener().open_external({file});
        const Slic3r::Domain::SelectionId selected_meanwhile{project_interactor->new_project()};
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK_FALSE(exists(original));
        CHECK(exists(selected_meanwhile));
        CHECK(workbench.projects().size() == 2);
    }
    SECTION("closed while the project was loading")
    {
        opener().open_external({file});
        const Slic3r::Domain::SelectionId selected_meanwhile{project_interactor->new_project()};
        project_interactor->remove_project(original);
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(exists(selected_meanwhile));
        CHECK(workbench.projects().size() == 2);
    }
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "R1 finding 6: a directory does not count as a model", "[R1]")
{
    const fs::path file      = project_file("project.3mf");
    const fs::path directory = temp.path() / "parts.stl";
    fs::create_directory(directory);

    CHECK(opener().open_external({file, directory}) == std::vector<fs::path>{file});
    CHECK(events.unsupported == std::vector<fs::path>{directory});
    REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
    CHECK(workbench.projects().size() == 1);
}

namespace {
// AppInstanceCheck.cpp get_init_params_in_string() of 66ee81e4e8 (anonymous namespace, copied).
std::string sender_66ee(const std::vector<std::string>& argv)
{
    std::string result;
    for (const std::string& arg : argv) {
        std::string token = arg;
        boost::system::error_code ec;
        if (boost::filesystem::exists(token, ec)) {
            const boost::filesystem::path absolute = boost::filesystem::absolute(token, ec);
            if (!ec) {
                token = absolute.string();
            }
        }
        result += Slic3r::Biz::Algorithms::escape_string_cstyle(token);
        result += ";";
    }
    return result;
}

// compose_message_json() of AppInstanceMessageHandlerLinux.cpp of 66ee81e4e8 (copied).
std::string compose_66ee(const std::string& type, const std::string& data)
{
    return "{ \"type\" : \"" + type + "\" , \"data\" : \"" + data + "\"}";
}

struct PrimaryInstance : Slic3r::Biz::Platform::ISingleInstanceChecker
{
    bool is_another_running() override { return false; }
    bool is_primary_instance() override { return true; }
};

struct OpenedFiles : Slic3r::Biz::Platform::IAppInstanceMessageContentListener
{
    std::vector<std::vector<fs::path>> batches;
    void on_open_models(const std::vector<fs::path>& paths) override { batches.push_back(paths); }
};

/**
 * @brief Runs the sender in sender_dir and the receiver (the real handler) in receiver_dir.
 */
std::vector<std::vector<fs::path>> forward_66ee(
    Slic3r::App::Platform::StdMainThreadDispatcher& dispatcher,
    const std::vector<std::string>& argv,
    const fs::path& sender_dir,
    const fs::path& receiver_dir
)
{
    using Slic3r::Biz::Platform::PlatformServices;
    const fs::path previous = fs::current_path();
    fs::current_path(sender_dir);
    const std::string message = compose_66ee("CLI", sender_66ee(argv));
    fs::current_path(receiver_dir);
    PlatformServices::instance().set_single_instance_checker(std::make_unique<PrimaryInstance>());
    OpenedFiles opened;
    PlatformServices::instance().app_instance_message_handler()
        .add_listener<Slic3r::Biz::Platform::IAppInstanceMessageContentListener>(&opened);
    PlatformServices::instance().app_instance_message_handler().handle_message(message);
    ::Tests::dispatch_for(dispatcher, std::chrono::milliseconds(200));
    PlatformServices::instance().app_instance_message_handler()
        .remove_listener<Slic3r::Biz::Platform::IAppInstanceMessageContentListener>(&opened);
    PlatformServices::instance().set_single_instance_checker(nullptr);
    fs::current_path(previous);
    return opened.batches;
}
} // namespace

TEST_CASE_METHOD(FileOpeningInteractorFixture, "R1 finding 4: a missing relative file opens the receiver's file", "[R1]")
{
    const fs::path a = temp.path() / "A";
    const fs::path b = temp.path() / "B";
    fs::create_directories(a);
    fs::create_directories(b);
    { std::ofstream(a / "project.3mf") << "x"; }
    // Run in B where project.3mf does not exist; the primary instance runs in A.
    const auto batches = forward_66ee(dispatcher, {"project.3mf"}, b, a);
    CHECK(batches.empty()); // expected: nothing of A is opened, B/project.3mf is reported missing
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "R1 finding 4: an option value is forwarded as a file", "[R1]")
{
    const fs::path dir = temp.path() / "work";
    fs::create_directories(dir);
    { std::ofstream(dir / "draft.3mf") << "x"; }
    { std::ofstream(dir / "project.3mf") << "x"; }
    const auto batches = forward_66ee(dispatcher, {"--printer-profile", "draft.3mf", "project.3mf"}, dir, dir);
    REQUIRE(batches.size() == 1);
    CHECK(batches[0] == std::vector<fs::path>{dir / "project.3mf"}); // expected: only the positional input
}

TEST_CASE_METHOD(FileOpeningInteractorFixture, "R1 finding 5: a directory with a semicolon is not forwarded", "[R1]")
{
    const fs::path dir = temp.path() / "prints;2026";
    fs::create_directories(dir);
    { std::ofstream(dir / "part.stl") << "x"; }
    const auto batches = forward_66ee(dispatcher, {"part.stl"}, dir, dir);
    REQUIRE(batches.size() == 1);
    CHECK(batches[0] == std::vector<fs::path>{dir / "part.stl"});
}
