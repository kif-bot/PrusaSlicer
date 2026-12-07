#pragma once

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

#include <chrono>
#include <system_error>

namespace Slic3r::Biz::Utils {

/**
 * @brief An exclusive advisory lock on a lock file, held by the object until it is destroyed.
 *
 * It makes "read a shared file, merge, replace it" one step across the processes which use the
 * same lock file, for example two instances of the application which share a data folder. Only
 * code which takes the lock is held back: the lock does not stop anybody from reading or writing
 * the files it guards.
 *
 * The lock belongs to the open lock file, not to the process or thread, so two FileLock objects
 * on the same file also exclude each other within one process. It is released when the object is
 * destroyed, and by the system when the process ends in any way (a crash, a kill), so a holder
 * which exits never leaves it locked. The lock file itself stays: removing it would let two
 * processes lock two different files of the same name.
 * - POSIX systems (Linux, macOS): flock() on the lock file.
 * - Windows: LockFileEx() on the first byte of the lock file.
 */
class FileLock
{
public:
    /**
     * @brief Locks the file @p path, creating it when it does not exist. Waits while another holder
     * has the lock, but not longer than @p timeout, so that a holder which hangs does not block
     * the caller.
     * @return The lock; std::errc::timed_out when another holder kept the lock for the whole
     * @p timeout; another error when the file cannot be opened or locked (a missing folder, a
     * file system which does not support locks).
     */
    [[nodiscard]] static tl::expected<FileLock, std::error_code>
    acquire(const boost::filesystem::path& path, std::chrono::milliseconds timeout);

    FileLock(FileLock&& other) noexcept;
    FileLock& operator=(FileLock&& other) noexcept;
    FileLock(const FileLock&)            = delete;
    FileLock& operator=(const FileLock&) = delete;
    ~FileLock();

private:
#ifdef _WIN32
    using Handle = void*;
#else
    using Handle = int;
#endif
    explicit FileLock(Handle handle) noexcept;
    static Handle invalid_handle() noexcept;
    void release() noexcept;

    /** @brief The open lock file, the invalid handle after a move. */
    Handle m_handle;
};

} // namespace Slic3r::Biz::Utils
