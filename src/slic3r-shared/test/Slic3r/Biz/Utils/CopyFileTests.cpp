#include "Slic3r/Biz/Utils/CopyFile.hpp"

#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <iterator>
#include <string>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = boost::filesystem;
using Slic3r::Biz::Utils::copy_file;
using Slic3r::Biz::Utils::CopyFileResult;
using Slic3r::Biz::Utils::rename_file;

namespace {

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

size_t entry_count(const fs::path& dir)
{
    return static_cast<size_t>(
        std::distance(fs::directory_iterator(dir), fs::directory_iterator())
    );
}

} // namespace

TEST_CASE("A renamed file replaces the target", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path source = dir.path() / "source.json";
    const fs::path target = dir.path() / "target.json";
    boost::nowide::ofstream(source.string(), std::ios::binary) << "new";
    boost::nowide::ofstream(target.string(), std::ios::binary) << "old";

    CHECK_FALSE(rename_file(source.string(), target.string()));
    CHECK(read_file(target) == "new");
    CHECK_FALSE(fs::exists(source));
}

TEST_CASE("A rename which fails keeps the target", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path target = dir.path() / "target.json";
    boost::nowide::ofstream(target.string(), std::ios::binary) << "old";

    // The source does not exist, so the rename fails.
    CHECK(rename_file((dir.path() / "missing.json").string(), target.string()));
    CHECK(read_file(target) == "old");
}

TEST_CASE("A copied file has the content of the source and no temporary file is left", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path source = dir.path() / "source.gcode";
    boost::nowide::ofstream(source.string(), std::ios::binary) << "G1 X10\n";
    const fs::path target = dir.path() / "target.gcode";

    std::string error;
    CHECK(copy_file(source.string(), target.string(), error, true) == CopyFileResult::Success);
    CHECK(read_file(target) == "G1 X10\n");
    CHECK(entry_count(dir.path()) == 2);
}

TEST_CASE(
    "A copy that cannot be renamed into place reports why and leaves no temporary file",
    "[CopyFile]"
)
{
    const Tests::TestTempDir dir;
    const fs::path source = dir.path() / "source.gcode";
    boost::nowide::ofstream(source.string(), std::ios::binary) << "G1 X10\n";
    // A folder that is not empty cannot be replaced by a file.
    const fs::path target = dir.path() / "target.gcode";
    fs::create_directory(target);
    boost::nowide::ofstream((target / "kept.gcode").string()) << "kept";

    std::string error;
    CHECK(copy_file(source.string(), target.string(), error) == CopyFileResult::FailRenaming);
    CHECK_FALSE(error.empty());
    CHECK(entry_count(dir.path()) == 2);
    CHECK(read_file(target / "kept.gcode") == "kept");
}

#ifndef _WIN32
TEST_CASE("A copy onto an empty folder fails and keeps the folder", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path source = dir.path() / "source.gcode";
    boost::nowide::ofstream(source.string(), std::ios::binary) << "G1 X10\n";
    // Named like an export file. The folder used to be removed and replaced by the file.
    const fs::path target = dir.path() / "target.gcode";
    fs::create_directory(target);

    std::string error;
    CHECK(copy_file(source.string(), target.string(), error) == CopyFileResult::FailRenaming);
    CHECK_FALSE(error.empty());
    CHECK(fs::is_directory(target));
    CHECK(fs::is_empty(target));
    CHECK(entry_count(dir.path()) == 2);
}
#endif

TEST_CASE("A copy keeps a file that already had the temporary name", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path target = dir.path() / "target.gcode";
    // For example the temporary file of another export to the same folder.
    const fs::path other = dir.path() / "target.gcode.tmp";
    boost::nowide::ofstream(other.string(), std::ios::binary) << "other export";

    std::string error;
    SECTION("the copy succeeds under another temporary name")
    {
        const fs::path source = dir.path() / "source.gcode";
        boost::nowide::ofstream(source.string(), std::ios::binary) << "G1 X10\n";
        CHECK(copy_file(source.string(), target.string(), error) == CopyFileResult::Success);
        CHECK(read_file(target) == "G1 X10\n");
        CHECK(entry_count(dir.path()) == 3);
    }
    SECTION("the copy fails")
    {
        CHECK(
            copy_file((dir.path() / "missing.gcode").string(), target.string(), error)
            == CopyFileResult::FailCopyFile
        );
        CHECK(entry_count(dir.path()) == 1);
    }
    CHECK(read_file(other) == "other export");
}

#ifndef _WIN32
TEST_CASE("A failed copy keeps a symbolic link that had the temporary name", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path target = dir.path() / "target.gcode";
    const fs::path link   = dir.path() / "target.gcode.tmp";
    fs::create_symlink(dir.path() / "nowhere", link);

    std::string error;
    CHECK(
        copy_file((dir.path() / "missing.gcode").string(), target.string(), error)
        == CopyFileResult::FailCopyFile
    );
    CHECK(fs::is_symlink(link));
    CHECK(entry_count(dir.path()) == 1);
}
#endif

#ifndef _WIN32
TEST_CASE("A target folder that refuses the existence check is reported, not thrown", "[CopyFile]")
{
    const Tests::TestTempDir dir;
    const fs::path source = dir.path() / "source.gcode";
    boost::nowide::ofstream(source.string(), std::ios::binary) << "G1 X10\n";

    const std::string refusal = GENERATE("folder without permissions", "symbolic link loop");
    CAPTURE(refusal);
    fs::path folder = dir.path() / "folder";
    if (refusal == "folder without permissions") {
        if (::geteuid() == 0) {
            SKIP("The superuser may enter any folder.");
        }
        // Like a share or a removable drive that refuses the check (EACCES).
        fs::create_directory(folder);
        fs::permissions(folder, fs::no_perms);
    } else {
        // Refused for any user (ELOOP).
        fs::create_symlink(folder, folder);
    }

    std::string error;
    CopyFileResult result = CopyFileResult::Success;
    CHECK_NOTHROW(result = copy_file(source.string(), (folder / "target.gcode").string(), error));
    CHECK(result == CopyFileResult::FailCopyFile);
    CHECK_FALSE(error.empty());

    boost::system::error_code ignored;
    fs::permissions(folder, fs::owner_all, ignored);
}
#endif
