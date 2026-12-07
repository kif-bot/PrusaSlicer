#pragma once

#include "Slic3r/Biz/Utils/TestHooks.hpp"

#include <functional>
#include <utility>

#ifndef _WIN32
#include <cerrno>
#endif

namespace Tests {

/** @brief Errors of an attempt to lock a file, for LockAttemptScope to report. */
namespace LockError {
#ifdef _WIN32
/** @brief Another holder has the lock: ERROR_LOCK_VIOLATION. */
constexpr int held_elsewhere = 33;
/** @brief The file system has no locks: ERROR_NOT_SUPPORTED. */
constexpr int unsupported = 50;
/** @brief Another error: ERROR_ACCESS_DENIED. */
constexpr int other = 5;
#else
/** @brief Another holder has the lock, as a network share (SMB) reports it. */
constexpr int held_elsewhere = EACCES;
constexpr int unsupported    = EOPNOTSUPP;
constexpr int other          = EIO;
/**
 * @brief No free lock record, or the NFS lock service out of reach: a passing failure, which also
 * comes while another writer holds the lock.
 */
constexpr int no_lock_resources = ENOLCK;
#endif
} // namespace LockError

/**
 * @brief Calls @p attempt before each attempt of Slic3r::Biz::Utils::FileLock::acquire() to lock
 * a file on this thread, for the lifetime of the object; see
 * Slic3r::Biz::Utils::TestHooks::LockAttempt. A non-zero result fails the attempt with that error.
 */
class LockAttemptScope
{
public:
    explicit LockAttemptScope(std::function<int()> attempt) :
        m_attempt{std::move(attempt)},
        m_previous{Slic3r::Biz::Utils::TestHooks::lock_attempt()}
    {
        Slic3r::Biz::Utils::TestHooks::lock_attempt() = {
            .function = [](void* context)
            { return (*static_cast<std::function<int()>*>(context))(); },
            .context  = &m_attempt,
        };
    }

    ~LockAttemptScope()
    {
        Slic3r::Biz::Utils::TestHooks::lock_attempt() = m_previous;
    }

    LockAttemptScope(const LockAttemptScope&)            = delete;
    LockAttemptScope& operator=(const LockAttemptScope&) = delete;

private:
    std::function<int()> m_attempt;
    const Slic3r::Biz::Utils::TestHooks::LockAttempt m_previous;
};

} // namespace Tests
