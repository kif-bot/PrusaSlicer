#include "Slic3r/Biz/Utils/FileLock.hpp"

#include "Slic3r/Biz/Utils/TestHooks.hpp"

#include <algorithm>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <boost/nowide/convert.hpp>
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace Slic3r::Biz::Utils {

namespace {

/** @brief How long acquire() sleeps between two attempts while another holder has the lock. */
constexpr std::chrono::milliseconds retry_interval{10};

/**
 * @brief Sleeps until the next attempt, but not past @p deadline.
 * @return false when the deadline has passed, also during the sleep: no attempt is left.
 */
bool wait_for_next_attempt(const std::chrono::steady_clock::time_point deadline)
{
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
        return false;
    }
    std::this_thread::sleep_for(
        std::min<std::chrono::steady_clock::duration>(retry_interval, deadline - now)
    );
    return std::chrono::steady_clock::now() < deadline;
}

/** @brief Sets @p failed_step, when given, to @p step. */
void report_step(FileLock::Step* const failed_step, const FileLock::Step step)
{
    if (failed_step != nullptr) {
        *failed_step = step;
    }
}

/** @brief The error the test hook reports for @p operation, 0 to go on. */
int test_hook_error(const TestHooks::LockOperation operation)
{
    const TestHooks::LockAttempt& hook = TestHooks::lock_attempt();
    return hook.function != nullptr ? hook.function(hook.context, operation) : 0;
}

} // namespace

namespace TestHooks {

LockAttempt& lock_attempt()
{
    constinit thread_local LockAttempt hook;
    return hook;
}

} // namespace TestHooks

#ifdef _WIN32

tl::expected<FileLock, std::error_code> FileLock::acquire(
    const boost::filesystem::path& path,
    const std::chrono::milliseconds budget,
    Step* const failed_step
)
{
    const auto deadline = std::chrono::steady_clock::now() + budget;
    if (const int error = test_hook_error(TestHooks::LockOperation::Open)) {
        report_step(failed_step, Step::Open);
        return tl::unexpected(std::error_code(error, std::system_category()));
    }
    // Shared for everything, so that the lock file never stands in the way of another holder.
    const HANDLE handle = ::CreateFileW(
        boost::nowide::widen(path.string()).c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (handle == INVALID_HANDLE_VALUE) {
        report_step(failed_step, Step::Open);
        return tl::unexpected(
            std::error_code(static_cast<int>(::GetLastError()), std::system_category())
        );
    }
    for (;;) {
        DWORD error = static_cast<DWORD>(test_hook_error(TestHooks::LockOperation::Lock));
        if (error == 0) {
            OVERLAPPED overlapped{};
            if (::LockFileEx(
                    handle,
                    LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                    0,
                    1,
                    0,
                    &overlapped
                ))
            {
                return FileLock{handle};
            }
            error = ::GetLastError();
        }
        report_step(failed_step, Step::Lock);
        if (error != ERROR_LOCK_VIOLATION) {
            ::CloseHandle(handle);
            return tl::unexpected(std::error_code(static_cast<int>(error), std::system_category()));
        }
        if (!wait_for_next_attempt(deadline)) {
            ::CloseHandle(handle);
            return tl::unexpected(std::make_error_code(std::errc::timed_out));
        }
    }
}

bool FileLock::is_unsupported(const std::error_code& error, const Step failed_step)
{
    return failed_step == Step::Lock
        && error.category() == std::system_category()
        && (error.value() == ERROR_NOT_SUPPORTED || error.value() == ERROR_INVALID_FUNCTION);
}

FileLock::Handle FileLock::invalid_handle() noexcept
{
    return INVALID_HANDLE_VALUE;
}

void FileLock::release() noexcept
{
    if (m_handle == invalid_handle()) {
        return;
    }
    // Explicitly: closing the handle releases the lock too, but not at once.
    OVERLAPPED overlapped{};
    ::UnlockFileEx(m_handle, 0, 1, 0, &overlapped);
    ::CloseHandle(m_handle);
    m_handle = invalid_handle();
}

#else

tl::expected<FileLock, std::error_code> FileLock::acquire(
    const boost::filesystem::path& path,
    const std::chrono::milliseconds budget,
    Step* const failed_step
)
{
    const auto deadline = std::chrono::steady_clock::now() + budget;
    if (const int error = test_hook_error(TestHooks::LockOperation::Open)) {
        report_step(failed_step, Step::Open);
        return tl::unexpected(std::error_code(error, std::generic_category()));
    }
    // For reading and writing: on NFS, Linux emulates flock() with a byte-range lock, which needs
    // a file open for writing. Not inherited by a program the process starts.
    const int descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (descriptor == -1) {
        report_step(failed_step, Step::Open);
        return tl::unexpected(std::error_code(errno, std::generic_category()));
    }
    for (;;) {
        int error = test_hook_error(TestHooks::LockOperation::Lock);
        if (error == 0) {
            if (::flock(descriptor, LOCK_EX | LOCK_NB) == 0) {
                return FileLock{descriptor};
            }
            error = errno;
        }
        report_step(failed_step, Step::Lock);
        // Held by another holder. A network share (SMB) reports EACCES for that, too.
        const bool held_elsewhere = error == EWOULDBLOCK || error == EAGAIN || error == EACCES;
        if (error != EINTR && !held_elsewhere) {
            ::close(descriptor);
            return tl::unexpected(std::error_code(error, std::generic_category()));
        }
        // Interrupted by a signal: tried again at once, within the budget.
        if (error == EINTR ? std::chrono::steady_clock::now() >= deadline :
                             !wait_for_next_attempt(deadline))
        {
            ::close(descriptor);
            return tl::unexpected(std::make_error_code(std::errc::timed_out));
        }
    }
}

bool FileLock::is_unsupported(const std::error_code& error, const Step failed_step)
{
    return failed_step == Step::Lock
        && error.category() == std::generic_category()
        && (error.value() == ENOTSUP || error.value() == EOPNOTSUPP || error.value() == ENOSYS);
}

FileLock::Handle FileLock::invalid_handle() noexcept
{
    return -1;
}

void FileLock::release() noexcept
{
    if (m_handle == invalid_handle()) {
        return;
    }
    // Closing the descriptor releases the lock, unless a child made by fork() alone shares it.
    ::close(m_handle);
    m_handle = invalid_handle();
}

#endif

std::string FileLock::describe_failure(
    const boost::filesystem::path& path,
    const std::error_code& error,
    const Step failed_step
)
{
    if (error == std::errc::timed_out) {
        return "another instance holds the lock " + path.string();
    }
    return std::string{failed_step == Step::Open ? "unable to open the lock file " :
                                                   "unable to lock the lock file "}
        + path.string() + ": " + error.message();
}

FileLock::FileLock(const Handle handle) noexcept : m_handle{handle} {}

FileLock::FileLock(FileLock&& other) noexcept :
    m_handle{std::exchange(other.m_handle, invalid_handle())}
{}

FileLock& FileLock::operator=(FileLock&& other) noexcept
{
    if (this != &other) {
        release();
        m_handle = std::exchange(other.m_handle, invalid_handle());
    }
    return *this;
}

FileLock::~FileLock()
{
    release();
}

} // namespace Slic3r::Biz::Utils
