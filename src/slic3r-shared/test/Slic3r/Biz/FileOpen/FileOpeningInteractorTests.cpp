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
#include "Slic3r/TestUtils/InvalidUtf8Names.hpp"
#include "Slic3r/TestUtils/JobManagerScope.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include "ArchiveTestUtils.hpp"

#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/nowide/filesystem.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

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
    std::vector<fs::path> missing;
    std::vector<fs::path> invalid_name;

    void on_unsupported_files_skipped(const std::vector<fs::path>& files) override
    {
        unsupported.insert(unsupported.end(), files.begin(), files.end());
    }

    void on_missing_files_skipped(const std::vector<fs::path>& files) override
    {
        missing.insert(missing.end(), files.begin(), files.end());
    }

    void on_invalid_names_skipped(const std::vector<fs::path>& files) override
    {
        invalid_name.insert(invalid_name.end(), files.begin(), files.end());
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

/**
 * @brief Unsaved changes write project backups to the data directory, which is the test data.
 */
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

    DataDirScope(const DataDirScope&)            = delete;
    DataDirScope& operator=(const DataDirScope&) = delete;

private:
    std::string m_previous;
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
     * @param with_model false for a project with settings only.
     */
    fs::path project_file(const std::string& name, bool with_model = true)
    {
        const fs::path file = temp.path() / name;
        Slic3r::Domain::Project project;
        project.config_containers().emplace_back(std::make_unique<Slic3r::Domain::ConfigContainer>());
        project_interactor->preset_interactor().initialize_config_container_with_default(
            *project.config_containers().front()
        );
        if (!with_model) {
            Slic3r::store_3mf(file.string(), project);
            return file;
        }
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

    bool project_exists(Slic3r::Domain::SelectionId project_id) const
    {
        return workbench.projects().contains(project_id);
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
    ::Tests::TestTempDir temp;
    const auto file = [&temp](const std::string& name)
    {
        const fs::path path = temp.path() / name;
        write_file(path, "content");
        return path;
    };
    const auto directory = [&temp](const std::string& name)
    {
        const fs::path path = temp.path() / name;
        fs::create_directory(path);
        return path;
    };

    const OpenableFiles files = split_openable_files({
        file("a.stl"),
        file("B.STL"),
        file("c.3mf"),
        file("D.3MF"),
        file("e.obj"),
        file("f.Step"),
        file("g.stp"),
        file("h.svg"),
        file("i.zip"),
        file("print.gcode"),
        file("print.bgcode"),
        file("notes.txt"),
        directory("directory"),
        directory("parts.stl"),
        directory("archive.zip"),
        temp.path() / "missing.stl",
        temp.path() / "missing",
    });
    CHECK(
        files.openable
        == std::vector<fs::path>{
            temp.path() / "a.stl",
            temp.path() / "B.STL",
            temp.path() / "c.3mf",
            temp.path() / "D.3MF",
            temp.path() / "e.obj",
            temp.path() / "f.Step",
            temp.path() / "g.stp",
            temp.path() / "h.svg",
            temp.path() / "i.zip",
        }
    );
    CHECK(
        files.unsupported
        == std::vector<fs::path>{
            temp.path() / "print.gcode",
            temp.path() / "print.bgcode",
            temp.path() / "notes.txt",
            temp.path() / "directory",
            temp.path() / "parts.stl",
            temp.path() / "archive.zip",
        }
    );
    CHECK(
        files.missing == std::vector<fs::path>{temp.path() / "missing.stl", temp.path() / "missing"}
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
        std::optional<FileLoadResult> done;
        CHECK(opener().open_external({gcode}, [&done](FileLoadResult r) { done = r; }).empty());
        CHECK(done == FileLoadResult::Failed);
        CHECK(events.unsupported == std::vector<fs::path>{gcode});
        CHECK(workbench.projects().size() == 1);
        CHECK(project_interactor->selected_project_is_empty());
    }
    SECTION("missing files")
    {
        const fs::path missing = temp.path() / "missing.stl";
        const fs::path stl     = stl_file("part.stl");
        CHECK(opener().open_external({missing, stl}) == std::vector<fs::path>{stl});
        CHECK(events.missing == std::vector<fs::path>{missing});
        CHECK(events.unsupported.empty());
        REQUIRE(wait_until([&] { return selected_objects().size() == 1; }));
    }
}

#ifndef _WIN32
// A POSIX command line passes the bytes of a file name unchanged, in whatever encoding they are.
TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external skips a name which is not valid UTF-8",
    "[FileOpen][FileOpeningInteractor]"
)
{
    if (!::Tests::accepts_invalid_utf8_names(temp.path())) {
        SKIP("The file system does not store a name which is not valid UTF-8 as it is.");
    }
    const fs::path invalid = stl_file("part-\xff.stl");
    const fs::path stl     = stl_file("part.stl");
    CHECK(split_openable_files({invalid}).invalid_name == std::vector<fs::path>{invalid});
    CHECK(split_openable_files({invalid}).openable.empty());

    CHECK(opener().open_external({invalid, stl}) == std::vector<fs::path>{stl});
    CHECK(events.invalid_name == std::vector<fs::path>{invalid});
    CHECK(events.missing.empty());
    CHECK(events.unsupported.empty());
    REQUIRE(wait_until([&] { return selected_objects().size() == 1; }));
    CHECK(fs::path(selected_objects().front()->input_file) == stl);
    // Names are stored in UTF-8: an object named after the file would make the backup throw.
    CHECK_NOTHROW(Slic3r::store_3mf((temp.path() / "stored.3mf").string(), selected_project()));
}
#endif

#ifndef _WIN32
TEST_CASE("paths_from_command_line names a file by its valid name", "[FileOpen]")
{
    // Started in a directory whose name is not valid UTF-8, with "../part.stl".
    ::Tests::TestTempDir temp;
    if (!::Tests::accepts_invalid_utf8_names(temp.path())) {
        SKIP("The file system does not store a name which is not valid UTF-8 as it is.");
    }
    const fs::path base = fs::canonical(temp.path());
    write_file(base / "part.stl", make_stl_bytes());
    const fs::path invalid_directory = base / "dir-\xff";
    fs::create_directory(invalid_directory);
    const fs::path previous = fs::current_path();
    fs::current_path(invalid_directory);
    const std::vector<fs::path> paths =
        paths_from_command_line({"../part.stl", "part.stl", "missing/../../part.stl"});
    fs::current_path(previous);

    REQUIRE(paths.size() == 3);
    CHECK(paths[0] == base / "part.stl");
    const OpenableFiles files = split_openable_files(paths);
    CHECK(files.openable == std::vector<fs::path>{base / "part.stl"});
    // A file in that directory really has an invalid name. "missing" does not exist, so the last
    // path names no file, though it would without "missing/..".
    CHECK(
        files.invalid_name
        == std::vector<fs::path>{
            invalid_directory / "part.stl",
            invalid_directory / "missing/../../part.stl",
        }
    );
}
#endif

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external does not count a directory as a model",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const fs::path file      = project_file("project.3mf");
    const fs::path directory = temp.path() / "parts.stl";
    fs::create_directory(directory);

    CHECK(opener().open_external({file, directory}) == std::vector<fs::path>{file});
    CHECK(events.unsupported == std::vector<fs::path>{directory});
    // The project opens with its settings, not as geometry next to the directory.
    REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
    CHECK(workbench.projects().size() == 1);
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
    "FileOpeningInteractor open_external replaces only a disposable project",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const DataDirScope data_dir_scope{temp.path()};
    const Slic3r::Domain::SelectionId original{project_interactor->selected_project_id()};
    const fs::path file = project_file("project.3mf");
    CHECK(project_interactor->is_disposable_project(original));

    SECTION("unsaved preset changes are kept")
    {
        // What PresetInteractor does when the user selects another printer.
        project_interactor->backup_store().invalidate_backup(original);
        CHECK_FALSE(project_interactor->is_disposable_project(original));
        opener().open_external({file});
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(workbench.projects().size() == 2);
        CHECK(project_exists(original));
    }
    SECTION("changed while the project was loading")
    {
        opener().open_external({file});
        project_interactor->backup_store().invalidate_backup(original);
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(workbench.projects().size() == 2);
        CHECK(project_exists(original));
    }
    SECTION("another project selected while the project was loading")
    {
        opener().open_external({file});
        const Slic3r::Domain::SelectionId selected_meanwhile{project_interactor->new_project()};
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        // Both stay open, also the one the file was opened from.
        CHECK(project_exists(original));
        CHECK(project_exists(selected_meanwhile));
        CHECK(workbench.projects().size() == 3);
    }
    SECTION("selected again before the project was loaded")
    {
        opener().open_external({file});
        const Slic3r::Domain::SelectionId selected_meanwhile{project_interactor->new_project()};
        project_interactor->select_project(original);
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK_FALSE(project_exists(original));
        CHECK(project_exists(selected_meanwhile));
        CHECK(workbench.projects().size() == 2);
    }
    SECTION("closed while the project was loading")
    {
        opener().open_external({file});
        const Slic3r::Domain::SelectionId selected_meanwhile{project_interactor->new_project()};
        project_interactor->remove_project(original);
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(project_exists(selected_meanwhile));
        CHECK(workbench.projects().size() == 2);
    }
    SECTION("a saved project is not disposable")
    {
        project_interactor->save_project(original, temp.path() / "saved.3mf", {});
        CHECK_FALSE(project_interactor->is_disposable_project(original));
        opener().open_external({file});
        REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
        CHECK(project_exists(original));
    }
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external keeps a project loaded without a file",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const DataDirScope data_dir_scope{temp.path()};
    // Settings only: no objects, and no file path, because it was extracted from the archive.
    const fs::path archive = write_zip(
        temp.path() / "settings.zip",
        {{"settings.3mf", read_file(project_file("source.3mf", false))}}
    );
    std::optional<FileLoadResult> archive_done;
    // File > Import ZIP archive.
    opener().open({archive}, {}, [&archive_done](FileLoadResult r) { archive_done = r; });
    REQUIRE(wait_until([&] { return archive_done.has_value(); }));
    REQUIRE(archive_done == FileLoadResult::Loaded);
    const Slic3r::Domain::SelectionId from_archive{project_interactor->selected_project_id()};
    CHECK(selected_project().file_name() == "settings");
    CHECK(selected_project().loaded_file_path().empty());
    CHECK(selected_objects().empty());
    CHECK_FALSE(project_interactor->is_disposable_project(from_archive));

    const fs::path file = project_file("project.3mf");
    opener().open_external({file});
    REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == file; }));
    CHECK(project_exists(from_archive));
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external opens a 3mf next to an archive as a project",
    "[FileOpen][FileOpeningInteractor]"
)
{
    // The archive is not counted: the 3mf is the only file, the archive follows on its own.
    const DataDirScope data_dir_scope{temp.path()};
    const fs::path file    = project_file("project.3mf");
    const fs::path archive = write_zip(temp.path() / "parts.zip", {{"part.stl", make_stl_bytes()}});
    const Slic3r::Domain::SelectionId original{project_interactor->selected_project_id()};
    std::optional<FileLoadResult> done;
    const auto on_done = [&done](FileLoadResult r) { done = r; };

    SECTION("in place of the disposable project")
    {
        opener().open_external({file, archive}, on_done);
        REQUIRE(wait_until([&] { return done.has_value(); }));
        CHECK(done == FileLoadResult::Loaded);
        CHECK(selected_project().loaded_file_path() == file);
        CHECK_FALSE(project_exists(original));
        CHECK(workbench.projects().size() == 1);
    }
    SECTION("next to a project which is not disposable")
    {
        project_interactor->backup_store().invalidate_backup(original);
        opener().open_external({archive, file}, on_done);
        REQUIRE(wait_until([&] { return done.has_value(); }));
        CHECK(done == FileLoadResult::Loaded);
        CHECK(selected_project().loaded_file_path() == file);
        CHECK(project_exists(original));
        CHECK(object_count(original) == 0);
        CHECK(workbench.projects().size() == 2);
    }
    // The model of the archive goes to the selected project, which is the opened one now.
    CHECK(selected_objects().size() == 2);
    REQUIRE(wait_until([&] { return extraction_count() == 0; }));
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external adds the model of an archive to the selected project",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const fs::path archive = write_zip(temp.path() / "part.zip", {{"part.stl", make_stl_bytes()}});
    const Slic3r::Domain::SelectionId original{project_interactor->selected_project_id()};
    CHECK(project_interactor->is_disposable_project(original));
    std::optional<FileLoadResult> done;
    const auto on_done = [&done](FileLoadResult r) { done = r; };

    SECTION("the disposable project is still selected")
    {
        opener().open_external({archive}, on_done);
        REQUIRE(wait_until([&] { return done.has_value(); }));
        CHECK(done == FileLoadResult::Loaded);
        CHECK(workbench.projects().size() == 1);
        CHECK(object_count(original) == 1);
    }
    SECTION("a project with a model selected during the extraction")
    {
        opener().open_external({archive}, on_done);
        // Before the extraction job reports its result, which the dispatcher delivers only below.
        const Slic3r::Domain::SelectionId selected_meanwhile{project_interactor->new_project()};
        Slic3r::Domain::ModelObject* object = selected_project().model().add_object();
        Slic3r::Biz::Algorithms::ModelObject::
            add_volume(object, Slic3r::Biz::Algorithms::TriangleMesh::make_cube(10.0, 10.0, 10.0));
        object->add_instance();
        REQUIRE(wait_until([&] { return done.has_value(); }));
        CHECK(done == FileLoadResult::Loaded);
        // No project of its own: the model joins the selected one, the other stays as it was.
        CHECK(workbench.projects().size() == 2);
        CHECK(project_interactor->selected_project_id() == selected_meanwhile);
        CHECK(object_count(selected_meanwhile) == 2);
        CHECK(object_count(original) == 0);
    }
    REQUIRE(wait_until([&] { return extraction_count() == 0; }));
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open_external opens separate batches each on its own",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const fs::path first  = project_file("first.3mf");
    const fs::path second = project_file("second.3mf");
    bool first_done       = false;
    opener().open_external({first}, [&first_done](FileLoadResult) { first_done = true; });
    REQUIRE(wait_until([&] { return first_done; }));
    opener().open_external({second});
    REQUIRE(wait_until([&] { return selected_project().loaded_file_path() == second; }));
    REQUIRE(workbench.projects().size() == 2);
    for (const auto& [id, project] : workbench.projects()) {
        CHECK((project.loaded_file_path() == first || project.loaded_file_path() == second));
    }
}

TEST_CASE_METHOD(
    FileOpeningInteractorFixture,
    "FileOpeningInteractor open calls on_done once everything is opened",
    "[FileOpen][FileOpeningInteractor]"
)
{
    const fs::path archive = write_zip(
        temp.path() / "models.zip",
        {{"a.stl", make_stl_bytes()}, {"b.stl", make_stl_bytes()}}
    );
    std::vector<FileLoadResult> results;
    const auto on_done = [&results](FileLoadResult result) { results.push_back(result); };

    SECTION("archive dialog closed")
    {
        ArchiveSelectionDone done;
        opener().set_archive_dialog(
            [&](std::vector<ArchiveFile>, OpenFilesOptions, ArchiveSelectionDone d)
            {
                done = std::move(d);
                return true;
            }
        );
        opener().open({archive}, {}, on_done);
        REQUIRE(wait_until([&] { return static_cast<bool>(done); }));
        CHECK(results.empty());
        done(std::nullopt);
        CHECK(results == std::vector<FileLoadResult>{FileLoadResult::Cancelled});
    }
    SECTION("archive dialog can't be shown")
    {
        opener().set_archive_dialog(
            [](std::vector<ArchiveFile>, OpenFilesOptions, ArchiveSelectionDone) { return false; }
        );
        opener().open({archive}, {}, on_done);
        REQUIRE(wait_until([&] { return !results.empty(); }));
        CHECK(results == std::vector<FileLoadResult>{FileLoadResult::Cancelled});
    }
    SECTION("files and an archive")
    {
        opener().set_archive_dialog(
            [](std::vector<ArchiveFile> files, OpenFilesOptions, ArchiveSelectionDone d)
            {
                d(ArchiveSelection{.models = {files[0].path}});
                return true;
            }
        );
        opener().open({archive, stl_file("part.stl")}, {}, on_done);
        REQUIRE(wait_until([&] { return !results.empty(); }));
        CHECK(results == std::vector<FileLoadResult>{FileLoadResult::Loaded});
        CHECK(selected_objects().size() == 2);
    }
    SECTION("a project from an archive")
    {
        const fs::path single = write_zip(
            temp.path() / "single.zip",
            {{"project.3mf", read_file(project_file("source.3mf"))}}
        );
        opener().open({single}, {}, on_done);
        REQUIRE(wait_until([&] { return !results.empty(); }));
        CHECK(results == std::vector<FileLoadResult>{FileLoadResult::Loaded});
        CHECK(workbench.projects().size() == 2);
    }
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
