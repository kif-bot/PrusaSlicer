#include "Slic3r/Biz/Utils/AtomicFile.hpp"
#include "Slic3r/TestUtils/BeforeReplaceScope.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <cstdint>
#include <future>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/xattr.h>
#endif

namespace fs = boost::filesystem;
using Slic3r::Biz::Utils::is_temporary_file_name;
using Slic3r::Biz::Utils::write_file_atomically;
using Slic3r::Biz::Utils::write_file_atomically_with;

namespace {

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
    if (!file) {
        throw std::runtime_error("write failed");
    }
}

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

TEST_CASE("The test hook acts only before the replacement of its file", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file  = dir.path() / "settings.json";
    const fs::path other = dir.path() / "other.json";
    write_file(file, "old");

    int calls = 0;
    // The content of the file before the write which the hook acts in.
    std::string previous = "old";
    {
        const Tests::BeforeReplaceScope hook{
            file,
            [&]()
            {
                ++calls;
                // The new content is complete, the file is not replaced yet.
                CHECK(read_file(file) == previous);
            }
        };
        REQUIRE_FALSE(write_file_atomically(file, "new"));
        previous = "new";
        REQUIRE_FALSE(write_file_atomically(other, "other"));
        CHECK(calls == 1);

        // A failing hook fails the write, which leaves the file and no temporary file behind.
        {
            const Tests::BeforeReplaceScope
                failing{other, []() { throw std::runtime_error("the test hook fails"); }};
            CHECK(write_file_atomically(other, "changed"));
            CHECK(read_file(other) == "other");
            CHECK(entry_count(dir.path()) == 2);
        }
        // The previous hook is back.
        REQUIRE_FALSE(write_file_atomically(file, "newer"));
        CHECK(calls == 2);
    }
    REQUIRE_FALSE(write_file_atomically(file, "newest"));
    CHECK(calls == 2);
    CHECK(read_file(file) == "newest");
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

#ifndef _WIN32
TEST_CASE("A file which cannot be checked for a link is not taken as a file", "[AtomicFile]")
{
    if (::geteuid() == 0) {
        SKIP("The superuser may search any folder.");
    }
    TemporaryDir dir;
    // A folder which may not be searched: whether the file in it is a link cannot be told.
    const fs::path closed = dir.path() / "closed";
    fs::create_directories(closed);
    fs::permissions(closed, fs::owner_read | fs::owner_write);
    fs::path target;
    const std::error_code error =
        Slic3r::Biz::Utils::resolve_link(closed / "settings.json", target);
    fs::permissions(closed, fs::owner_all);
    CHECK(error);
    // With the category of the system, as the file system reported it.
    CHECK(error.category() == std::system_category());
    CHECK(error == std::errc::permission_denied);

    // A file which does not exist yet is no error: it is the file to create.
    CHECK_FALSE(Slic3r::Biz::Utils::resolve_link(dir.path() / "new.json", target));
    CHECK(target == dir.path() / "new.json");
}
#endif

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

TEST_CASE("A named pipe is written through and stays a pipe", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path pipe = dir.path() / "cache.json";
    REQUIRE(::mkfifo(pipe.c_str(), 0600) == 0);
    // A reader is waiting, so that opening the pipe for writing does not block. Nothing is read
    // before the write, and the data fits into the pipe.
    const int reader = ::open(pipe.c_str(), O_RDONLY | O_NONBLOCK);
    REQUIRE(reader != -1);

    SECTION("with the content")
    {
        CHECK_FALSE(write_file_atomically(pipe, "data"));
    }
    SECTION("with a function")
    {
        CHECK_FALSE(
            write_file_atomically_with(pipe, [](const fs::path& path) { write_file(path, "data"); })
        );
    }

    char buffer[16]{};
    const ssize_t size = ::read(reader, buffer, sizeof(buffer));
    ::close(reader);
    CHECK(std::string(buffer, size > 0 ? static_cast<size_t>(size) : 0) == "data");
    CHECK(fs::status(pipe).type() == fs::fifo_file);
    CHECK(entry_count(dir.path()) == 1);
}

TEST_CASE("A named pipe nobody reads fails at once and stays a pipe", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path pipe = dir.path() / "cache.json";
    REQUIRE(::mkfifo(pipe.c_str(), 0600) == 0);
    bool called           = false;
    const auto write_pipe = GENERATE(as<std::string>{}, "with the content", "with a function");

    // Written on another thread, so that a write waiting for a reader is told and released.
    std::promise<std::error_code> result;
    std::future<std::error_code> done = result.get_future();
    std::thread writer(
        [&]
        {
            result.set_value(
                write_pipe == "with the content" ?
                    write_file_atomically(pipe, "data") :
                    write_file_atomically_with(
                        pipe,
                        [&called](const fs::path& path)
                        {
                            called = true;
                            write_file(path, "data");
                        }
                    )
            );
        }
    );
    const bool returned = done.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
    if (!returned) {
        // A reader lets the waiting write go on, so that the test ends.
        const int reader = ::open(pipe.c_str(), O_RDONLY | O_NONBLOCK);
        writer.join();
        if (reader != -1) {
            ::close(reader);
        }
    } else {
        writer.join();
    }
    INFO(write_pipe);
    REQUIRE(returned);
    CHECK(done.get() == std::make_error_code(std::errc::no_such_device_or_address));
    CHECK_FALSE(called);
    CHECK(fs::status(pipe).type() == fs::fifo_file);
    CHECK(entry_count(dir.path()) == 1);
}
#endif

TEST_CASE("A folder is not replaced", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path folder = dir.path() / "settings.json";
    fs::create_directory(folder);
    bool written = false;

    SECTION("with the content")
    {
        CHECK(write_file_atomically(folder, "new"));
    }
    SECTION("with a function")
    {
        CHECK(write_file_atomically_with(
            folder,
            [&written](const fs::path& path)
            {
                written = true;
                write_file(path, "new");
            }
        ));
        CHECK_FALSE(written);
    }

    CHECK(fs::is_directory(folder));
    CHECK(fs::is_empty(folder));
    CHECK(entry_count(dir.path()) == 1);
}

TEST_CASE("A file written atomically by a function replaces the old one", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "project.3mf";
    write_file(file, "old");

    REQUIRE_FALSE(write_file_atomically_with(
        file,
        [&](const fs::path& temporary)
        {
            CHECK(temporary.parent_path() == dir.path());
            CHECK(temporary != file);
            write_file(temporary, "new");
        }
    ));
    CHECK(read_file(file) == "new");
    CHECK(entry_count(dir.path()) == 1);
}

TEST_CASE("A function which fails to write keeps the old file", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "project.3mf";
    write_file(file, "old");

    CHECK_THROWS_AS(
        write_file_atomically_with(
            file,
            [](const fs::path& temporary)
            {
                write_file(temporary, "incomplete");
                throw std::runtime_error("the disk is full");
            }
        ),
        std::runtime_error
    );
    CHECK(read_file(file) == "old");
    // No temporary file is left beside it.
    CHECK(entry_count(dir.path()) == 1);

    SECTION("the directory does not exist")
    {
        const fs::path missing = dir.path() / "missing" / "project.3mf";
        bool written           = false;
        CHECK(write_file_atomically_with(missing, [&](const fs::path&) { written = true; }));
        CHECK_FALSE(written);
        CHECK_FALSE(fs::exists(missing));
    }
}

#ifndef _WIN32
TEST_CASE("A new file written by a function gets the permissions of a new file", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file      = dir.path() / "project.3mf";
    const mode_t old_umask   = ::umask(022);
    const std::error_code ec = write_file_atomically_with(
        file,
        [](const fs::path& temporary) { write_file(temporary, "new"); }
    );
    ::umask(old_umask);

    REQUIRE_FALSE(ec);
    CHECK(
        (fs::status(file).permissions() & fs::all_all)
        == (fs::owner_read | fs::owner_write | fs::group_read | fs::others_read)
    );

    SECTION("a umask without write permission gives a read-only file with the content")
    {
        const fs::path read_only    = dir.path() / "read-only.3mf";
        const mode_t previous       = ::umask(0222);
        const std::error_code error = write_file_atomically_with(
            read_only,
            [](const fs::path& temporary) { write_file(temporary, "content"); }
        );
        ::umask(previous);

        REQUIRE_FALSE(error);
        CHECK(read_file(read_only) == "content");
        CHECK(
            (fs::status(read_only).permissions() & fs::all_all)
            == (fs::owner_read | fs::group_read | fs::others_read)
        );
    }

    SECTION("a replaced file keeps its permissions")
    {
        fs::permissions(file, fs::owner_read | fs::owner_write);
        REQUIRE_FALSE(write_file_atomically_with(
            file,
            [](const fs::path& temporary) { write_file(temporary, "newer"); }
        ));
        CHECK(read_file(file) == "newer");
        CHECK((fs::status(file).permissions() & fs::all_all) == (fs::owner_read | fs::owner_write));
    }
}
#endif

#ifndef _WIN32
TEST_CASE("A file with the longest possible name is written atomically", "[AtomicFile]")
{
    TemporaryDir dir;
    // 255 bytes, the longest file name most file systems allow. The temporary file beside it gets a
    // shorter name.
    const std::string name = GENERATE(
        std::string(251, 'a') + ".3mf",
        // Two bytes for each character, the shortened name must not end inside one.
        []
        {
            std::string name;
            for (int i = 0; i < 125; ++i) {
                name += "\xc3\xa9";
            }
            return name + "x.3mf";
        }()
    );
    const fs::path file = dir.path() / name;
    write_file(file, "old");

    REQUIRE_FALSE(write_file_atomically_with(
        file,
        [&](const fs::path& temporary)
        {
            CHECK(temporary.filename().string().size() <= 255);
            write_file(temporary, "new");
        }
    ));
    CHECK(read_file(file) == "new");
    CHECK(entry_count(dir.path()) == 1);
}
#endif

#ifndef _WIN32
TEST_CASE("A file with more names is written in place and keeps them", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "project.3mf";
    const fs::path link = dir.path() / "link.3mf";
    write_file(file, "a longer old content");
    fs::create_hard_link(file, link);

    fs::path written;
    REQUIRE_FALSE(write_file_atomically_with(
        file,
        [&](const fs::path& path)
        {
            written = path;
            write_file(path, "new");
        }
    ));
    // A rename would leave the old content under the other name.
    CHECK(written == file);
    CHECK(read_file(file) == "new");
    CHECK(read_file(link) == "new");
    CHECK(fs::hard_link_count(file) == 2);
    // No temporary file is left beside it.
    CHECK(entry_count(dir.path()) == 2);

    SECTION("a file the user may write but not read")
    {
        fs::permissions(file, fs::owner_write);
        const std::error_code error = write_file_atomically_with(
            file,
            [](const fs::path& path) { write_file(path, "newer"); }
        );
        fs::permissions(file, fs::owner_read | fs::owner_write);
        CHECK_FALSE(error);
        CHECK(read_file(link) == "newer");
    }

    SECTION("in a folder which allows no new files")
    {
        if (::geteuid() == 0) {
            SKIP("The superuser may create files in any folder.");
        }
        fs::permissions(dir.path(), fs::owner_read | fs::owner_exe);
        const std::error_code error = write_file_atomically_with(
            file,
            [](const fs::path& path) { write_file(path, "newer"); }
        );
        fs::permissions(dir.path(), fs::owner_all);
        // Written in place, as without an atomic write.
        CHECK_FALSE(error);
        CHECK(read_file(file) == "newer");
        CHECK(read_file(link) == "newer");
    }
}

TEST_CASE("A secret file in a folder which allows no new files is written in place", "[AtomicFile]")
{
    if (::geteuid() == 0) {
        SKIP("The superuser may create files in any folder.");
    }
    TemporaryDir dir;
    const fs::path file = dir.path() / "printer.json";
    write_file(file, "old");
    fs::permissions(dir.path(), fs::owner_read | fs::owner_exe);

    struct RestorePermissions
    {
        fs::path dir;

        ~RestorePermissions()
        {
            fs::permissions(dir, fs::owner_all);
        }
    } restore{dir.path()};

    const auto write_new = [](const fs::path& path) { write_file(path, "new"); };

    SECTION("an ordinary file, such as a project, is not written")
    {
        const std::error_code error = write_file_atomically_with(file, write_new);
        CHECK(error == std::errc::permission_denied);
        CHECK(read_file(file) == "old");
    }
    SECTION("a secret file is written in place, as without an atomic write")
    {
        CHECK_FALSE(
            write_file_atomically_with(file, write_new, Slic3r::Biz::Utils::ContentSecrecy::Secret)
        );
        CHECK(read_file(file) == "new");
    }
    SECTION("a new secret file is not created")
    {
        const fs::path new_file = dir.path() / "other.json";
        CHECK(write_file_atomically_with(
            new_file,
            write_new,
            Slic3r::Biz::Utils::ContentSecrecy::Secret
        ));
        CHECK_FALSE(fs::exists(new_file));
    }
    CHECK(entry_count(dir.path()) == 1);
    CHECK(fs::hard_link_count(file) == 1);
}
#endif

#ifdef __linux__
namespace {

// The extended attributes which hold POSIX access control lists, see acl(5).
constexpr const char* access_acl  = "system.posix_acl_access";
constexpr const char* default_acl = "system.posix_acl_default";

/**
 * @brief An access control list in the extended attribute format: the owner, the group and others
 * may read and write, the user `nobody` may read.
 */
std::string acl_with_nobody()
{
    std::string acl;
    const auto add = [&acl](const uint32_t value, const size_t size)
    {
        for (size_t i = 0; i < size; ++i) {
            acl += static_cast<char>((value >> (8 * i)) & 0xFF);
        }
    };
    const auto entry = [&add](const uint16_t tag, const uint16_t permissions, const uint32_t id)
    {
        add(tag, 2);
        add(permissions, 2);
        add(id, 4);
    };
    constexpr uint32_t undefined_id = 0xFFFFFFFF;
    add(2, 4); // version
    entry(0x01, 6, undefined_id); // owner
    entry(0x02, 4, 65534); // user nobody
    entry(0x04, 6, undefined_id); // group
    entry(0x10, 6, undefined_id); // mask
    entry(0x20, 4, undefined_id); // others
    return acl;
}

/**
 * @brief The extended attribute @p name of @p path, empty when there is none.
 */
std::string attribute(const fs::path& path, const char* name)
{
    char buffer[256];
    const ssize_t size = ::getxattr(path.c_str(), name, buffer, sizeof(buffer));
    return size > 0 ? std::string(buffer, static_cast<size_t>(size)) : std::string();
}

bool set_attribute(const fs::path& path, const char* name, const std::string& value)
{
    return ::setxattr(path.c_str(), name, value.data(), value.size(), 0) == 0;
}

} // namespace

TEST_CASE("A replaced file keeps its access control list", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "project.3mf";
    write_file(file, "old");
    const std::string acl = acl_with_nobody();

    SECTION("the entries of the replaced file stay")
    {
        if (!set_attribute(file, access_acl, acl)) {
            SKIP("Access control lists are not available.");
        }
        REQUIRE_FALSE(write_file_atomically_with(
            file,
            [](const fs::path& temporary) { write_file(temporary, "new"); }
        ));
        CHECK(read_file(file) == "new");
        CHECK(attribute(file, access_acl) == acl);
    }

    SECTION("a file without entries gets none from its folder")
    {
        if (!set_attribute(dir.path(), default_acl, acl)) {
            SKIP("Access control lists are not available.");
        }
        // A new file of the folder gets the entries.
        const fs::path other = dir.path() / "other.3mf";
        write_file(other, "other");
        REQUIRE_FALSE(attribute(other, access_acl).empty());

        REQUIRE_FALSE(write_file_atomically_with(
            file,
            [](const fs::path& temporary) { write_file(temporary, "new"); }
        ));
        CHECK(read_file(file) == "new");
        CHECK(attribute(file, access_acl).empty());
    }
}
#endif

TEST_CASE("The temporary file of a write is told apart from other files", "[AtomicFile]")
{
    TemporaryDir dir;
    const fs::path file = dir.path() / "printer.json";
    fs::path written;
    REQUIRE_FALSE(write_file_atomically_with(
        file,
        [&written](const fs::path& temporary)
        {
            written = temporary;
            write_file(temporary, "new");
        }
    ));
    CHECK(is_temporary_file_name(written.filename().string()));
    CHECK_FALSE(is_temporary_file_name(file.filename().string()));
    CHECK_FALSE(is_temporary_file_name("partial.json"));
    // A temporary file without the start of the file name, as in a deep folder on Windows.
    CHECK(is_temporary_file_name(".1234-0.partial"));
    // Other files which merely end the same.
    CHECK_FALSE(is_temporary_file_name("office.partial"));
    CHECK_FALSE(is_temporary_file_name("office.1234.partial"));
    CHECK_FALSE(is_temporary_file_name("office.1234-.partial"));
    CHECK_FALSE(is_temporary_file_name("office.-0.partial"));
    CHECK_FALSE(is_temporary_file_name("office1234-0.partial"));
    // The start of the file name is at most 32 bytes long.
    CHECK(is_temporary_file_name("office-recovered-printer-for-the.1234-0.partial"));
    CHECK_FALSE(is_temporary_file_name("office-recovered-printer-for-the-workshop.1234-0.partial"));

    // The temporary file of a file with a long name.
    const fs::path long_file = dir.path() / (std::string(60, 'p') + ".json");
    REQUIRE_FALSE(write_file_atomically_with(
        long_file,
        [&written](const fs::path& temporary)
        {
            written = temporary;
            write_file(temporary, "new");
        }
    ));
    CHECK(written.filename().string().starts_with(std::string(32, 'p') + "."));
    CHECK(is_temporary_file_name(written.filename().string()));
    CHECK_FALSE(is_temporary_file_name(long_file.filename().string()));
}
