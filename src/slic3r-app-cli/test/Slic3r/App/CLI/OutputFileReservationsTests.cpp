#include <catch2/catch_test_macros.hpp>

#include "CLITestUtils.hpp"

#include "Slic3r/App/CLI/OutputFileReservations.hpp"

#include <iterator>
#include <string>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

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

TEST_CASE("Output file reservations keep the written files", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path kept_path     = temp_dir.path() / "kept.gcode";
    const fs::path released_path = temp_dir.path() / "released.gcode";
    const fs::path other_path    = temp_dir.path() / "other.gcode";

    {
        OutputFileReservations reservations;
        REQUIRE(reservations.reserve(kept_path).status == Status::Reserved);
        REQUIRE(reservations.reserve(released_path).status == Status::Reserved);
        REQUIRE(reservations.reserve(other_path).status == Status::Reserved);

        write_text(kept_path, "written");
        reservations.keep(kept_path);

        reservations.release(released_path);
        CHECK_FALSE(fs::exists(released_path));
        // A released file can be reserved again.
        CHECK(reservations.reserve(released_path).status == Status::Reserved);
        CHECK(fs::exists(other_path));
    }
    CHECK(read_text(kept_path) == "written");
    CHECK_FALSE(fs::exists(released_path));
    CHECK_FALSE(fs::exists(other_path));
}

TEST_CASE("Output file reservations never remove existing files", "[cli]")
{
    const ScopedTempDir temp_dir;
    const fs::path existing_path = temp_dir.path() / "existing.gcode";
    write_text(existing_path, "previous result");

    {
        OutputFileReservations reservations;
        CHECK(reservations.reserve(existing_path).status == Status::Reserved);
        CHECK(reservations.reserve(existing_path).status == Status::Collision);
        reservations.release(existing_path);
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
        reservations.release("job.gcode");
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
        REQUIRE(reservations.reserve(output_dir / "job.gcode").status == Status::Reserved);
        CHECK(reservations.reserve(output_dir / "alias.gcode").status == Status::Collision);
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
    fs::create_symlink(
        temp_dir.path() / "missing" / "job.gcode",
        temp_dir.path() / "broken",
        link_error
    );
    if (!link_error) {
        CHECK(reservations.reserve(temp_dir.path() / "broken").status == Status::Failed);
    }
}
