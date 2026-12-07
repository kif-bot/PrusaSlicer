#include "Slic3r/Biz/Utils/FileLock.hpp"

#include <boost/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = boost::filesystem;
using Slic3r::Biz::Utils::FileLock;

namespace {

class TemporaryDir
{
public:
    TemporaryDir() : m_dir{fs::temp_directory_path() / fs::unique_path("file-lock-%%%%-%%%%-%%%%")}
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

constexpr std::chrono::milliseconds short_timeout{100};

/**
 * @brief Tries to lock @p path for short_timeout. Checks that a failure comes within a bound, so
 * that a lock which is held never blocks for long.
 */
tl::expected<FileLock, std::error_code> try_lock(const fs::path& path)
{
    const auto start                             = std::chrono::steady_clock::now();
    tl::expected<FileLock, std::error_code> lock = FileLock::acquire(path, short_timeout);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
    return lock;
}

} // namespace

TEST_CASE("A file lock creates the lock file and excludes a second holder", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path path = dir.path() / "state.json.lock";

    std::optional<tl::expected<FileLock, std::error_code>> first = try_lock(path);
    REQUIRE(first->has_value());
    CHECK(fs::is_regular_file(path));

    // Also within one process: the lock belongs to the open file.
    const auto start                               = std::chrono::steady_clock::now();
    tl::expected<FileLock, std::error_code> second = try_lock(path);
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error() == std::errc::timed_out);
    CHECK(std::chrono::steady_clock::now() - start >= short_timeout);

    // A moved lock is still held, and released once.
    FileLock moved{std::move(**first)};
    first.reset();
    CHECK_FALSE(try_lock(path).has_value());

    FileLock assigned = std::move(moved);
    CHECK_FALSE(try_lock(path).has_value());

    {
        FileLock released = std::move(assigned);
    }
    {
        const tl::expected<FileLock, std::error_code> again = try_lock(path);
        CHECK(again.has_value());
    }
    // The lock file stays, so that every holder locks the same file.
    CHECK(fs::is_regular_file(path));
    CHECK(try_lock(path).has_value());
}

TEST_CASE("A file lock in a missing folder fails at once", "[FileLock]")
{
    TemporaryDir dir;
    const auto start = std::chrono::steady_clock::now();
    const tl::expected<FileLock, std::error_code> lock =
        FileLock::acquire(dir.path() / "missing" / "state.json.lock", std::chrono::seconds{60});
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
    REQUIRE_FALSE(lock.has_value());
    CHECK(lock.error() != std::errc::timed_out);
}

#ifndef _WIN32
TEST_CASE("A file lock held by a process which ends is free", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path path = dir.path() / "state.json.lock";
    // Only system calls in the child: the test process may have other threads.
    const std::string native = path.string();
    int locked[2];
    REQUIRE(::pipe(locked) == 0);
    const pid_t child = ::fork();
    REQUIRE(child != -1);
    if (child == 0) {
        const int descriptor = ::open(native.c_str(), O_RDWR | O_CREAT, 0666);
        if (descriptor == -1 || ::flock(descriptor, LOCK_EX) != 0) {
            ::_exit(1);
        }
        const char ready = 'x';
        if (::write(locked[1], &ready, 1) != 1) {
            ::_exit(1);
        }
        // Holds the lock until it is killed, as a holder which hangs or crashes.
        for (;;) {
            ::pause();
        }
    }
    ::close(locked[1]);
    char ready              = 0;
    const bool child_locked = ::read(locked[0], &ready, 1) == 1;
    ::close(locked[0]);
    if (!child_locked) {
        ::kill(child, SIGKILL);
        ::waitpid(child, nullptr, 0);
        FAIL("The child process could not lock the file.");
    }

    // Held by another process: the wait ends after the timeout.
    const tl::expected<FileLock, std::error_code> held = try_lock(path);
    REQUIRE_FALSE(held.has_value());
    CHECK(held.error() == std::errc::timed_out);

    // The holder dies without releasing the lock: the system releases it.
    ::kill(child, SIGKILL);
    int status = 0;
    REQUIRE(::waitpid(child, &status, 0) == child);
    CHECK(try_lock(path).has_value());
}
#endif
