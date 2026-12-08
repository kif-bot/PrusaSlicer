#include "Slic3r/Biz/Utils/FileLock.hpp"
#include "Slic3r/TestUtils/LockAttemptScope.hpp"

#include <boost/filesystem.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <utility>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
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

constexpr int held_elsewhere_error = Tests::LockError::held_elsewhere;
constexpr int unsupported_error    = Tests::LockError::unsupported;
constexpr int other_error          = Tests::LockError::other;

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

TEST_CASE("A file lock moved into another lock releases the lock that one held", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path first_path  = dir.path() / "first.json.lock";
    const fs::path second_path = dir.path() / "second.json.lock";
    tl::expected<FileLock, std::error_code> first  = try_lock(first_path);
    tl::expected<FileLock, std::error_code> second = try_lock(second_path);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());

    *first = std::move(*second);
    // The lock on the first file is released, the one on the second file is held by `first`.
    CHECK(try_lock(first_path).has_value());
    CHECK_FALSE(try_lock(second_path).has_value());

    // The moved-from lock releases nothing.
    second = tl::unexpected(std::make_error_code(std::errc::invalid_argument));
    CHECK_FALSE(try_lock(second_path).has_value());

    first = tl::unexpected(std::make_error_code(std::errc::invalid_argument));
    CHECK(try_lock(second_path).has_value());
}

TEST_CASE("A file lock tries again after an attempt which another holder makes fail", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path path = dir.path() / "state.json.lock";

    SECTION("Another holder keeps the lock: the budget ends")
    {
        const tl::expected<FileLock, std::error_code> other = try_lock(path);
        REQUIRE(other.has_value());
        int attempts = 0;
        // The first attempt fails as on a network share which reports EACCES for a held lock.
        const Tests::LockAttemptScope hook{
            [&]() { return attempts++ == 0 ? held_elsewhere_error : 0; }
        };
        const auto start                                   = std::chrono::steady_clock::now();
        const tl::expected<FileLock, std::error_code> lock = try_lock(path);
        REQUIRE_FALSE(lock.has_value());
        CHECK(lock.error() == std::errc::timed_out);
        CHECK(std::chrono::steady_clock::now() - start >= short_timeout);
        CHECK(attempts > 1);
    }

    SECTION("The other holder releases the lock: the next attempt gets it")
    {
        int attempts = 0;
        const Tests::LockAttemptScope hook{
            [&]() { return attempts++ < 3 ? held_elsewhere_error : 0; }
        };
        const tl::expected<FileLock, std::error_code> lock = try_lock(path);
        CHECK(lock.has_value());
        CHECK(attempts == 4);
    }

    SECTION("Every attempt fails: the budget ends")
    {
        int attempts = 0;
        const Tests::LockAttemptScope hook{[&]()
                                           {
                                               ++attempts;
                                               return held_elsewhere_error;
                                           }};
        const tl::expected<FileLock, std::error_code> lock = try_lock(path);
        REQUIRE_FALSE(lock.has_value());
        CHECK(lock.error() == std::errc::timed_out);
        CHECK(attempts > 1);
    }
}

TEST_CASE("A file lock reports a file system without locks", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path path = dir.path() / "state.json.lock";
    int attempts        = 0;
    FileLock::Step step = FileLock::Step::Open;

    SECTION("No lock support: reported at once")
    {
        const Tests::LockAttemptScope hook{[&]()
                                           {
                                               ++attempts;
                                               return unsupported_error;
                                           }};
        const tl::expected<FileLock, std::error_code> lock =
            FileLock::acquire(path, std::chrono::seconds{60}, &step);
        REQUIRE_FALSE(lock.has_value());
        CHECK(step == FileLock::Step::Lock);
        CHECK(FileLock::is_unsupported(lock.error(), step));
        CHECK(attempts == 1);
    }

    SECTION("Another error: reported at once, and not as missing lock support")
    {
        const Tests::LockAttemptScope hook{[&]()
                                           {
                                               ++attempts;
                                               return other_error;
                                           }};
        const tl::expected<FileLock, std::error_code> lock =
            FileLock::acquire(path, std::chrono::seconds{60}, &step);
        REQUIRE_FALSE(lock.has_value());
        CHECK_FALSE(FileLock::is_unsupported(lock.error(), step));
        CHECK(lock.error() != std::errc::timed_out);
        CHECK(attempts == 1);
    }

#ifndef _WIN32
    SECTION("No free lock record: reported at once, and not as missing lock support")
    {
        const Tests::LockAttemptScope hook{[&]()
                                           {
                                               ++attempts;
                                               return Tests::LockError::no_lock_resources;
                                           }};
        const tl::expected<FileLock, std::error_code> lock =
            FileLock::acquire(path, std::chrono::seconds{60}, &step);
        REQUIRE_FALSE(lock.has_value());
        CHECK_FALSE(FileLock::is_unsupported(lock.error(), step));
        CHECK(attempts == 1);
    }
#endif

    SECTION("No lock support reported by opening the lock file: not missing lock support")
    {
        // Opening tells nothing about whether an open lock file could be locked.
        const Tests::LockAttemptScope hook{
            [&]()
            {
                ++attempts;
                return unsupported_error;
            },
            Tests::LockAttemptScope::Operation::Open
        };
        const tl::expected<FileLock, std::error_code> lock =
            FileLock::acquire(path, std::chrono::seconds{60}, &step);
        REQUIRE_FALSE(lock.has_value());
        CHECK(step == FileLock::Step::Open);
        CHECK_FALSE(FileLock::is_unsupported(lock.error(), step));
        CHECK(attempts == 1);
    }

    CHECK_FALSE(FileLock::is_unsupported(
        std::make_error_code(std::errc::timed_out),
        FileLock::Step::Lock
    ));
    // Without the hook, the file system of the test has locks.
    CHECK(try_lock(path).has_value());
}

TEST_CASE("A file lock makes no attempt after its budget", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path path = dir.path() / "state.json.lock";
    int attempts        = 0;
    // The first attempt finds the lock held; a later one would get it.
    const Tests::LockAttemptScope hook{[&]() { return attempts++ == 0 ? held_elsewhere_error : 0; }
    };
    // The sleep before the next attempt uses up the whole budget.
    const tl::expected<FileLock, std::error_code> lock =
        FileLock::acquire(path, std::chrono::milliseconds{2});
    REQUIRE_FALSE(lock.has_value());
    CHECK(lock.error() == std::errc::timed_out);
    CHECK(attempts == 1);
}

TEST_CASE("A file lock tells the lock file and the step which failed", "[FileLock]")
{
    TemporaryDir dir;
    FileLock::Step step    = FileLock::Step::Lock;
    const fs::path missing = dir.path() / "missing" / "state.json.lock";
    const tl::expected<FileLock, std::error_code> not_opened =
        FileLock::acquire(missing, std::chrono::seconds{0}, &step);
    REQUIRE_FALSE(not_opened.has_value());
    CHECK(step == FileLock::Step::Open);
    const std::string open_failure = FileLock::describe_failure(missing, not_opened.error(), step);
    CHECK(open_failure.find("open") != std::string::npos);
    CHECK(open_failure.find(missing.string()) != std::string::npos);

    const fs::path path = dir.path() / "state.json.lock";
    const tl::expected<FileLock, std::error_code> held = try_lock(path);
    REQUIRE(held.has_value());
    const tl::expected<FileLock, std::error_code> busy =
        FileLock::acquire(path, std::chrono::seconds{0}, &step);
    REQUIRE_FALSE(busy.has_value());
    CHECK(step == FileLock::Step::Lock);
    CHECK(FileLock::describe_failure(path, busy.error(), step).find(path.string())
          != std::string::npos);
}

#ifndef _WIN32
TEST_CASE("A file lock which signals keep interrupting ends with its budget", "[FileLock]")
{
    TemporaryDir dir;
    int attempts = 0;
    const Tests::LockAttemptScope hook{[&]()
                                       {
                                           ++attempts;
                                           return EINTR;
                                       }};
    const auto start = std::chrono::steady_clock::now();
    const tl::expected<FileLock, std::error_code> lock = try_lock(dir.path() / "state.json.lock");
    REQUIRE_FALSE(lock.has_value());
    CHECK(lock.error() == std::errc::timed_out);
    CHECK(std::chrono::steady_clock::now() - start >= short_timeout);
    CHECK(attempts > 1);
}

TEST_CASE("A file lock held by a process which ends is free", "[FileLock]")
{
    TemporaryDir dir;
    const fs::path path = dir.path() / "state.json.lock";
    // Only system calls in the child: the test process may have other threads.
    const std::string native = path.string();
    int locked[2];
    REQUIRE(::pipe(locked) == 0);
    const pid_t child = ::fork();
    if (child == -1) {
        ::close(locked[0]);
        ::close(locked[1]);
        FAIL("The child process could not be started.");
    }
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
    // Kills and reaps the child however the test ends.
    struct Child
    {
        pid_t pid;
        int status{0};
        bool reaped{false};

        void kill_and_reap()
        {
            if (!reaped) {
                ::kill(pid, SIGKILL);
                pid_t result = -1;
                do {
                    result = ::waitpid(pid, &status, 0);
                } while (result == -1 && errno == EINTR);
                reaped = result == pid;
            }
        }

        ~Child()
        {
            kill_and_reap();
        }
    } guard{child};
    ::close(locked[1]);
    // Waits at most 10 s for the child to lock the file.
    pollfd ready_poll{.fd = locked[0], .events = POLLIN, .revents = 0};
    char ready              = 0;
    const bool child_locked = ::poll(&ready_poll, 1, 10'000) == 1
        && ::read(locked[0], &ready, 1) == 1;
    ::close(locked[0]);
    REQUIRE(child_locked);

    // Held by another process: the wait ends after the timeout.
    const tl::expected<FileLock, std::error_code> held = try_lock(path);
    REQUIRE_FALSE(held.has_value());
    CHECK(held.error() == std::errc::timed_out);

    // The holder dies without releasing the lock: the system releases it.
    guard.kill_and_reap();
    REQUIRE(guard.reaped);
    CHECK(WIFSIGNALED(guard.status));
    CHECK(WTERMSIG(guard.status) == SIGKILL);
    CHECK(try_lock(path).has_value());
}
#endif
