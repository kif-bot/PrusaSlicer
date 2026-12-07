#include "Slic3r/Biz/Utils/FileLock.hpp"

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

} // namespace

#ifdef _WIN32

tl::expected<FileLock, std::error_code>
FileLock::acquire(const boost::filesystem::path& path, const std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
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
        return tl::unexpected(
            std::error_code(static_cast<int>(::GetLastError()), std::system_category())
        );
    }
    for (;;) {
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
        const DWORD error = ::GetLastError();
        if (error != ERROR_LOCK_VIOLATION) {
            ::CloseHandle(handle);
            return tl::unexpected(std::error_code(static_cast<int>(error), std::system_category()));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            ::CloseHandle(handle);
            return tl::unexpected(std::make_error_code(std::errc::timed_out));
        }
        std::this_thread::sleep_for(retry_interval);
    }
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

tl::expected<FileLock, std::error_code>
FileLock::acquire(const boost::filesystem::path& path, const std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    // For reading and writing: on NFS, Linux emulates flock() with a byte-range lock, which needs
    // a file open for writing. Not inherited by a program the process starts.
    const int descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (descriptor == -1) {
        return tl::unexpected(std::error_code(errno, std::generic_category()));
    }
    for (;;) {
        if (::flock(descriptor, LOCK_EX | LOCK_NB) == 0) {
            return FileLock{descriptor};
        }
        const int error = errno;
        if (error == EINTR) {
            continue;
        }
        if (error != EWOULDBLOCK) {
            ::close(descriptor);
            return tl::unexpected(std::error_code(error, std::generic_category()));
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            ::close(descriptor);
            return tl::unexpected(std::make_error_code(std::errc::timed_out));
        }
        std::this_thread::sleep_for(retry_interval);
    }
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
    // Closing the only descriptor of the open file releases the lock.
    ::close(m_handle);
    m_handle = invalid_handle();
}

#endif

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
