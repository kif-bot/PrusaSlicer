#pragma once

#include <chrono>
#include <cstddef>

namespace Tests {

/**
 * @brief A host name whose resolution stalls while a StalledResolverScope lives.
 */
inline constexpr const char* STALLED_HOST = "stalled-resolver.test";

/**
 * @brief A host name that the system resolver resolves to 127.0.0.1, through the test seam of
 * StalledResolverScope. libcurl resolves it on its resolver threads, unlike an address.
 */
inline constexpr const char* LOOPBACK_HOST = "loopback-resolver.test";

/**
 * @brief Makes the system resolver stall for STALLED_HOST, as with an unreachable DNS server.
 *
 * Test seam: the test executable replaces getaddrinfo(), which libcurl's threaded resolver calls.
 * A resolution of STALLED_HOST blocks until the scope ends or max_stall passes, then fails with
 * EAI_NONAME. LOOPBACK_HOST resolves to 127.0.0.1, any other name is resolved by the system.
 * Without a scope, STALLED_HOST fails at once. Only Linux builds with glibc have the seam, see
 * supported().
 */
class StalledResolverScope
{
public:
    explicit StalledResolverScope(std::chrono::milliseconds max_stall = std::chrono::seconds(30));
    // Releases the stalled resolutions.
    ~StalledResolverScope();

    StalledResolverScope(const StalledResolverScope&)            = delete;
    StalledResolverScope& operator=(const StalledResolverScope&) = delete;

    static bool supported();

    /**
     * @brief Waits until a resolution of STALLED_HOST stalls.
     * @return false on the timeout.
     */
    bool wait_for_stall(std::chrono::milliseconds timeout) const;

    /**
     * @brief The number of resolutions of STALLED_HOST that stalled in this scope.
     */
    std::size_t stalled_count() const;
};

} // namespace Tests
