#include "Slic3r/Biz/Utils/AtomicFile.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>

#include <iterator>
#include <string>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = boost::filesystem;
using Slic3r::Biz::Utils::write_file_atomically;

namespace {

class TemporaryDir
{
public:
    TemporaryDir() :
        m_dir{fs::temp_directory_path() / fs::unique_path("atomic-file-%%%%-%%%%-%%%%")}
    {
        fs::create_directories(m_dir);
    }

    ~TemporaryDir()
    {
        boost::system::error_code ignored;
        fs::remove_all(m_dir, ignored);
    }

    const fs::path& path() const
    {
        return m_dir;
    }

private:
    fs::path m_dir;
};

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

TEST_CASE(
    "A file written atomically has the new content and no temporary file is left",
    "[AtomicFile]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "settings.json";

    REQUIRE_FALSE(write_file_atomically(file, "first"));
    CHECK(read_file(file) == "first");

    REQUIRE_FALSE(write_file_atomically(file, std::string("second\0with null", 16)));
    CHECK(read_file(file) == std::string("second\0with null", 16));

    REQUIRE_FALSE(write_file_atomically(file, ""));
    CHECK(read_file(file).empty());

    CHECK(entry_count(dir.path()) == 1);
}

TEST_CASE("A file which cannot be replaced keeps its content", "[AtomicFile]")
{
    TemporaryDir dir;

    SECTION("the directory does not exist")
    {
        const fs::path file = dir.path() / "missing" / "settings.json";
        CHECK(write_file_atomically(file, "content"));
        CHECK_FALSE(fs::exists(file));
    }
    SECTION("the target is a directory which is not empty")
    {
        const fs::path target = dir.path() / "settings.json";
        fs::create_directories(target / "inside");
        CHECK(write_file_atomically(target, "content"));
        CHECK(fs::is_directory(target / "inside"));
        // No temporary file is left beside it.
        CHECK(entry_count(dir.path()) == 1);
    }
}

#ifndef _WIN32
TEST_CASE("A link to the file stays a link", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path target = dir.path() / "shared.json";
    const fs::path link   = dir.path() / "settings.json";
    REQUIRE_FALSE(write_file_atomically(target, "old"));
    fs::create_symlink(target, link);

    REQUIRE_FALSE(write_file_atomically(link, "new"));
    CHECK(fs::is_symlink(link));
    CHECK(read_file(target) == "new");
    CHECK(entry_count(dir.path()) == 2);

    SECTION("the file it points to does not exist yet")
    {
        fs::remove(target);
        REQUIRE_FALSE(write_file_atomically(link, "created"));
        CHECK(fs::is_symlink(link));
        CHECK(read_file(target) == "created");
    }
}

TEST_CASE("A private file stays private when it is replaced", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "settings.json";
    REQUIRE_FALSE(write_file_atomically(file, "old"));
    fs::permissions(file, fs::owner_read | fs::owner_write);

    REQUIRE_FALSE(write_file_atomically(file, "new"));
    CHECK(read_file(file) == "new");
    CHECK((fs::status(file).permissions() & fs::all_all) == (fs::owner_read | fs::owner_write));
}

TEST_CASE("A read-only file is not replaced", "[AtomicFile]")
{
    if (::geteuid() == 0) {
        SKIP("The superuser may write any file.");
    }
    TemporaryDir dir;
    const fs::path file = dir.path() / "settings.json";
    REQUIRE_FALSE(write_file_atomically(file, "kept"));
    fs::permissions(file, fs::owner_read);

    CHECK(write_file_atomically(file, "new"));
    CHECK(read_file(file) == "kept");
    CHECK((fs::status(file).permissions() & fs::all_all) == fs::owner_read);
    CHECK(entry_count(dir.path()) == 1);
    fs::permissions(file, fs::owner_read | fs::owner_write);
}
#endif
