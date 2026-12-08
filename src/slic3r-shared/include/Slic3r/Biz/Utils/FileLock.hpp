#pragma once

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

#include <chrono>
#include <string>
#include <system_error>

namespace Slic3r::Biz::Utils {

/**
 * @brief Which save of a file which instances share waits for the lock of another instance, see
 * lock_budget().
 */
enum class SaveAttempt
{
    /// A save made while the application runs: the next one tries again, so it waits briefly.
    Periodic,
    /// The last save of a change, when the application closes: it waits longer, as a change which
    /// it does not save is lost.
    Final,
};

/**
 * @brief How long a save made as @p attempt waits while another instance saves the same files:
 * 0.5 s periodically, 5 s at the end. A save takes milliseconds, so a longer wait means that the
 * other instance hangs, or its file system is very slow.
 */
constexpr std::chrono::milliseconds lock_budget(const SaveAttempt attempt)
{
    return attempt == SaveAttempt::Final ? std::chrono::milliseconds{5000} :
                                           std::chrono::milliseconds{500};
}

/**
 * @brief An exclusive advisory lock on a lock file, held by the object until it is destroyed.
 *
 * It makes "read a shared file, merge, replace it" one step across the processes which use the
 * same lock file, for example two instances of the application which share a data folder. Only
 * code which takes the lock is held back: the lock does not stop anybody from reading or writing
 * the files it guards. All writers must see the same locks: a network share mounted with locks
 * local to each computer lets two computers hold "the" lock at once.
 *
 * The lock belongs to the open lock file, not to the process or thread, so two FileLock objects
 * on the same file also exclude each other within one process. It is released when the object is
 * destroyed, or by the system when the process ends in any way (a crash, a kill). The file is
 * not passed on to a program the process starts, but a child process made by fork() alone shares
 * it until that child ends too. The lock file itself stays: removing it would let two processes
 * lock two different files of the same name.
 * - POSIX systems (Linux, macOS): flock() on the lock file.
 * - Windows: LockFileEx() on the first byte of the lock file.
 */
class FileLock
{
public:
    /** @brief The step of acquire() which failed. */
    enum class Step
    {
        /// Opening (or creating) the lock file.
        Open,
        /// Locking the open file, including a timeout.
        Lock,
    };

    /**
     * @brief Locks the file @p path, creating it when it does not exist. While another holder has
     * the lock, it tries again until @p budget has passed, so that a holder which hangs does not
     * block the caller for long. The budget bounds the waiting for other holders only: opening
     * and locking a file on a network share can take longer on its own.
     *
     * An attempt which another holder makes fail is retried: POSIX EWOULDBLOCK and EAGAIN, and
     * EACCES, which a network share (SMB) reports for a lock held elsewhere; Windows
     * ERROR_LOCK_VIOLATION.
     * The first attempt is made at once, also with a zero budget; no attempt starts after the
     * budget has passed.
     * @param failed_step When given, set to the step which failed on a failure, for the log.
     * @return The lock; std::errc::timed_out when another holder kept the lock for the whole
     * @p budget; otherwise the error which opening or locking the file reported, see
     * is_unsupported(). @p failed_step tells which of the two.
     */
    [[nodiscard]] static tl::expected<FileLock, std::error_code> acquire(
        const boost::filesystem::path& path,
        std::chrono::milliseconds budget,
        Step* failed_step = nullptr
    );

    /**
     * @brief Whether @p error of acquire(), which failed in @p failed_step, says that the file
     * system does not support locks at all, so that no writer of the files there can lock them:
     * POSIX ENOTSUP, EOPNOTSUPP and ENOSYS; Windows ERROR_NOT_SUPPORTED and
     * ERROR_INVALID_FUNCTION.
     * - Only from Step::Lock: a lock file which cannot be opened says nothing about whether an
     *   open one could be locked.
     * - Not POSIX ENOLCK: it also reports a passing lack of resources (no free lock record, an
     *   NFS lock service out of reach) while another writer may hold the lock.
     */
    [[nodiscard]] static bool is_unsupported(const std::error_code& error, Step failed_step);

    /**
     * @brief Tells for the log why acquire() of the lock file @p path failed with @p error in
     * @p failed_step, naming the file, so that the user can correct its access, for example.
     */
    [[nodiscard]] static std::string describe_failure(
        const boost::filesystem::path& path,
        const std::error_code& error,
        Step failed_step
    );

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
