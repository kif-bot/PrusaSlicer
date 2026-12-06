#pragma once

#ifndef _WIN32

#include <catch2/catch_test_macros.hpp>

#include <csignal>
#include <sys/resource.h>

namespace Tests {

/**
 * @brief Limits the size of the files the process may write (as a full disk would), for the
 * lifetime of the object. Writing beyond the limit fails with EFBIG.
 */
class ScopedFileSizeLimit final
{
public:
    explicit ScopedFileSizeLimit(const rlim_t limit)
    {
        m_original_handler = std::signal(SIGXFSZ, SIG_IGN);
        REQUIRE(getrlimit(RLIMIT_FSIZE, &m_original_limit) == 0);
        rlimit new_limit   = m_original_limit;
        new_limit.rlim_cur = limit;
        REQUIRE(setrlimit(RLIMIT_FSIZE, &new_limit) == 0);
    }

    ~ScopedFileSizeLimit()
    {
        setrlimit(RLIMIT_FSIZE, &m_original_limit);
        std::signal(SIGXFSZ, m_original_handler);
    }

    ScopedFileSizeLimit(const ScopedFileSizeLimit&)            = delete;
    ScopedFileSizeLimit& operator=(const ScopedFileSizeLimit&) = delete;

private:
    rlimit m_original_limit{};
    void (*m_original_handler)(int){nullptr};
};

} // namespace Tests

#endif
