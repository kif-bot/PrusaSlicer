#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/OutputFileReservations.hpp"

#include <iterator>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using Slic3r::App::CLI::OutputFileReservations;
using namespace Slic3r::App::CLI::Test;

namespace fs = boost::filesystem;

namespace {

using Status = OutputFileReservations::Status;

void write_text(const fs::path& path, const std::string& text)
{
    boost::nowide::ofstream stream(path.string(), std::ios::binary);
    stream << text;
}

std::string read_text(const fs::path& path)
{
    boost::nowide::ifstream stream(path.string(), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

/**
 * @brief Tells whether the file system of @p directory tells apart names differing only in case.
 */
bool is_case_sensitive(const fs::path& directory)
{
    const fs::path probe = directory / "case-probe";
    write_text(probe, "");
    const bool result = !fs::exists(directory / "CASE-PROBE");
    fs::remove(probe);
    return result;
}

} // namespace

TEST_CASE("Output file reservations create the missing files", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path path = temp_dir.path() / "job.gcode";

    {
        OutputFileReservations reservations;
        CHECK(reservations.reserve(path).status == Status::Reserved);
        CHECK(fs::is_regular_file(path));
        CHECK(fs::file_size(path) == 0);
    }
    // Neither written nor kept: the file is removed.
    CHECK_FALSE(fs::exists(path));
}

TEST_CASE("Output file reservations remove only the empty files they created", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path path = temp_dir.path() / "job.gcode";

    SECTION("Another writer replaces the created file by its own empty file")
    {
        {
            OutputFileReservations reservations;
            REQUIRE(reservations.reserve(path).status == Status::Reserved);
            // E.g. another process exports into the name: it writes a temporary file and moves it
            // onto the name. The file is empty, only its identity tells it apart.
            write_text(temp_dir.path() / "other.tmp", "");
            fs::rename(temp_dir.path() / "other.tmp", path);
        }
        CHECK(fs::exists(path));
    }

    SECTION("Another writer replaces the created file by its result")
    {
        {
            OutputFileReservations reservations;
            REQUIRE(reservations.reserve(path).status == Status::Reserved);
            write_text(temp_dir.path() / "other.tmp", "other result");
            fs::rename(temp_dir.path() / "other.tmp", path);
        }
        CHECK(read_text(path) == "other result");
    }

    SECTION("Another writer writes into the created file")
    {
        {
            OutputFileReservations reservations;
            REQUIRE(reservations.reserve(path).status == Status::Reserved);
            write_text(path, "other result");
        }
        CHECK(read_text(path) == "other result");
    }

    SECTION("Another writer replaces the created file by a symbolic link")
    {
        write_text(temp_dir.path() / "target.gcode", "");
        {
            OutputFileReservations reservations;
            REQUIRE(reservations.reserve(path).status == Status::Reserved);
            fs::remove(path);
            boost::system::error_code link_error;
            fs::create_symlink(temp_dir.path() / "target.gcode", path, link_error);
            if (link_error) {
                SKIP("Symbolic links cannot be created: " << link_error.message());
            }
        }
        CHECK(fs::is_symlink(path));
        CHECK(fs::exists(temp_dir.path() / "target.gcode"));
    }
}

#ifndef _WIN32
TEST_CASE("Output file reservations reserve more files than can be open at once", "[cli]")
{
    const ScopedTempDir temp_dir;
    constexpr int file_count = 64;

    // The descriptor limit is lowered in a child process, so that it does not affect the tests.
    const pid_t child = ::fork();
    REQUIRE(child >= 0);
    if (child == 0) {
        // The child must not return into the test runner.
        int exit_code = 1;
        try {
            // The limit leaves a few more descriptors than are open, far fewer than the files.
            const int free_descriptor = ::open("/dev/null", O_RDONLY);
            struct rlimit limit{};
            if (free_descriptor < 0 || ::getrlimit(RLIMIT_NOFILE, &limit) != 0) {
                ::_exit(2);
            }
            ::close(free_descriptor);
            limit.rlim_cur = static_cast<rlim_t>(free_descriptor + 8);
            if (::setrlimit(RLIMIT_NOFILE, &limit) != 0) {
                ::_exit(2);
            }

            bool reserved = true;
            {
                OutputFileReservations reservations;
                for (int index = 0; index < file_count; ++index) {
                    const fs::path path =
                        temp_dir.path() / ("job" + std::to_string(index) + ".gcode");
                    reserved = reserved && reservations.reserve(path).status == Status::Reserved;
                }
            }
            boost::system::error_code error;
            const bool removed = fs::is_empty(temp_dir.path(), error) && !error;
            exit_code          = reserved && removed ? 0 : 1;
        } catch (...) {
            exit_code = 3;
        }
        ::_exit(exit_code);
    }

    int status = 0;
    REQUIRE(::waitpid(child, &status, 0) == child);
    REQUIRE(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
}
#endif

TEST_CASE("Output file reservations never remove existing files", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path existing_path = temp_dir.path() / "existing.gcode";
    write_text(existing_path, "previous result");

    {
        OutputFileReservations reservations;
        CHECK(reservations.reserve(existing_path).status == Status::Reserved);
        CHECK(reservations.reserve(existing_path).status == Status::Collision);
    }
    CHECK(read_text(existing_path) == "previous result");
}

TEST_CASE("Output file reservations remove what they created when a collision is found", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir / "sub");
    write_text(output_dir / "existing.gcode", "previous result");

    {
        OutputFileReservations reservations;
        REQUIRE(reservations.reserve(output_dir / "new.gcode").status == Status::Reserved);
        REQUIRE(reservations.reserve(output_dir / "existing.gcode").status == Status::Reserved);
        CHECK(
            reservations.reserve(output_dir / "sub" / ".." / "new.gcode").status
            == Status::Collision
        );
    }
    CHECK(list_file_names(output_dir) == std::vector<std::string>{"existing.gcode"});
    CHECK(read_text(output_dir / "existing.gcode") == "previous result");
}

TEST_CASE("Output file reservations find one file under several names", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir / "real");
    fs::create_directories(output_dir / "sub");

    OutputFileReservations reservations;

    SECTION("A parent directory reference")
    {
        REQUIRE(reservations.reserve(output_dir / "job.gcode").status == Status::Reserved);
        CHECK(
            reservations.reserve(output_dir / "sub" / ".." / "job.gcode").status
            == Status::Collision
        );
    }

    SECTION("A relative and an absolute path")
    {
        const fs::path previous_path = fs::current_path();
        fs::current_path(output_dir);
        const Status relative_status = reservations.reserve("job.gcode").status;
        const Status absolute_status = reservations.reserve(output_dir / "job.gcode").status;
        fs::current_path(previous_path);
        CHECK(relative_status == Status::Reserved);
        CHECK(absolute_status == Status::Collision);
    }

    SECTION("A symbolic link to a directory")
    {
        boost::system::error_code link_error;
        fs::create_directory_symlink(output_dir / "real", output_dir / "alias", link_error);
        if (link_error) {
            SKIP("Symbolic links cannot be created: " << link_error.message());
        }
        REQUIRE(reservations.reserve(output_dir / "real" / "job.gcode").status == Status::Reserved);
        CHECK(reservations.reserve(output_dir / "alias" / "job.gcode").status == Status::Collision);
    }

    SECTION("A symbolic link to a file that does not exist yet")
    {
        boost::system::error_code link_error;
        fs::create_symlink(output_dir / "job.gcode", output_dir / "alias.gcode", link_error);
        if (link_error) {
            SKIP("Symbolic links cannot be created: " << link_error.message());
        }

        SECTION("The file first")
        {
            REQUIRE(reservations.reserve(output_dir / "job.gcode").status == Status::Reserved);
            CHECK(reservations.reserve(output_dir / "alias.gcode").status == Status::Collision);
        }

        SECTION("The link first")
        {
            REQUIRE(reservations.reserve(output_dir / "alias.gcode").status == Status::Reserved);
            CHECK(reservations.reserve(output_dir / "job.gcode").status == Status::Collision);
        }
    }

    SECTION("A chain of relative symbolic links to a file that does not exist yet")
    {
        boost::system::error_code link_error;
        fs::create_symlink("job.gcode", output_dir / "real" / "alias.gcode", link_error);
        if (link_error) {
            SKIP("Symbolic links cannot be created: " << link_error.message());
        }
        fs::create_symlink("real/alias.gcode", output_dir / "chain.gcode");

        SECTION("The file first")
        {
            REQUIRE(
                reservations.reserve(output_dir / "real" / "job.gcode").status == Status::Reserved
            );
            CHECK(reservations.reserve(output_dir / "chain.gcode").status == Status::Collision);
        }

        SECTION("The links first")
        {
            REQUIRE(reservations.reserve(output_dir / "chain.gcode").status == Status::Reserved);
            CHECK(
                reservations.reserve(output_dir / "real" / "alias.gcode").status
                == Status::Collision
            );
            CHECK(
                reservations.reserve(output_dir / "real" / "job.gcode").status == Status::Collision
            );
        }
    }

    SECTION("A hard link")
    {
        REQUIRE(reservations.reserve(output_dir / "job.gcode").status == Status::Reserved);
        boost::system::error_code link_error;
        fs::create_hard_link(output_dir / "job.gcode", output_dir / "other.gcode", link_error);
        if (link_error) {
            SKIP("Hard links cannot be created: " << link_error.message());
        }
        CHECK(reservations.reserve(output_dir / "other.gcode").status == Status::Collision);
        fs::remove(output_dir / "other.gcode");
    }

    SECTION("Names differing in case only on a file system ignoring the case")
    {
        REQUIRE(reservations.reserve(output_dir / "Job.gcode").status == Status::Reserved);
        CHECK(
            reservations.reserve(output_dir / "job.gcode").status
            == (is_case_sensitive(output_dir) ? Status::Reserved : Status::Collision)
        );
    }
}

TEST_CASE("Output file reservations fail for names that cannot be files", "[cli]")
{
    const ScopedTempDir temp_dir;
    fs::create_directories(temp_dir.path() / "directory");

    OutputFileReservations reservations;
    CHECK(reservations.reserve(temp_dir.path() / "directory").status == Status::Failed);
    CHECK(reservations.reserve(temp_dir.path() / "missing" / "job.gcode").status == Status::Failed);

    boost::system::error_code link_error;
    fs::create_symlink(temp_dir.path() / "cycle_b", temp_dir.path() / "cycle_a", link_error);
    if (!link_error) {
        // A cycle of symbolic links names no file.
        fs::create_symlink(temp_dir.path() / "cycle_a", temp_dir.path() / "cycle_b");
        CHECK(reservations.reserve(temp_dir.path() / "cycle_a").status == Status::Failed);
    }
}

TEST_CASE("Output file reservations leave the symbolic links they follow", "[cli]")
{
    const ScopedTempDir temp_dir;
    boost::system::error_code link_error;
    fs::create_symlink(temp_dir.path() / "job.gcode", temp_dir.path() / "alias.gcode", link_error);
    if (link_error) {
        SKIP("Symbolic links cannot be created: " << link_error.message());
    }

    {
        OutputFileReservations reservations;
        REQUIRE(reservations.reserve(temp_dir.path() / "alias.gcode").status == Status::Reserved);
        // The file the link names is created, not the link replaced.
        CHECK(fs::is_symlink(temp_dir.path() / "alias.gcode"));
        CHECK(fs::is_regular_file(temp_dir.path() / "job.gcode"));
    }
    CHECK(fs::is_symlink(temp_dir.path() / "alias.gcode"));
    CHECK_FALSE(fs::exists(temp_dir.path() / "job.gcode"));
}

TEST_CASE(
    "Output file reservations reserve a symbolic link to a file that cannot be created as the link",
    "[cli]"
)
{
    // The link names the result of an earlier export in a directory removed since. The writers
    // moving their file into place replace the link itself.
    const ScopedTempDir temp_dir;
    const fs::path output_dir = temp_dir.path() / "out";
    fs::create_directories(output_dir / "sub");
    boost::system::error_code link_error;
    fs::create_symlink("retired/job.gcode", output_dir / "job.gcode", link_error);
    if (link_error) {
        SKIP("Symbolic links cannot be created: " << link_error.message());
    }

    {
        OutputFileReservations reservations;
        REQUIRE(reservations.reserve(output_dir / "job.gcode").status == Status::Reserved);
        CHECK(
            reservations.reserve(output_dir / "sub" / ".." / "job.gcode").status
            == Status::Collision
        );

        // Other links are replaced by their own files, also when they name the same file.
        fs::create_symlink("retired/job.gcode", output_dir / "other.gcode");
        CHECK(reservations.reserve(output_dir / "other.gcode").status == Status::Reserved);
        fs::create_symlink("job.gcode", output_dir / "chain.gcode");
        CHECK(reservations.reserve(output_dir / "chain.gcode").status == Status::Reserved);

        CHECK(reservations.reserve(output_dir / "new.gcode").status == Status::Reserved);
    }
    CHECK(fs::is_symlink(output_dir / "job.gcode"));
    CHECK(fs::read_symlink(output_dir / "job.gcode") == fs::path("retired/job.gcode"));
    CHECK_FALSE(fs::exists(output_dir / "retired"));
    CHECK_FALSE(fs::exists(output_dir / "new.gcode"));
}
