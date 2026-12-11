#include "StalledResolver.hpp"

#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>

#if defined(__linux__) && defined(__GLIBC__)
#define SLIC3R_TEST_STALLED_RESOLVER 1
#include <dlfcn.h>
#include <netdb.h>
#endif

namespace Tests {

namespace {

struct ResolverState
{
    std::mutex mutex;
    std::condition_variable changed;
    // A scope starts an epoch and releases it when it ends. A stalled resolution waits for the
    // release of its own epoch, so that a late one of an earlier scope never waits for a later one.
    std::uint64_t epoch{0};
    std::uint64_t released_epoch{0};
    std::chrono::milliseconds max_stall{0};
    std::size_t stalled_count{0};
};

ResolverState& state()
{
    // Never destroyed: a resolver thread which libcurl detached may still leave it at exit.
    static ResolverState* const instance = new ResolverState;
    return *instance;
}

} // namespace

StalledResolverScope::StalledResolverScope(std::chrono::milliseconds max_stall)
{
    ResolverState& s = state();
    std::lock_guard lock(s.mutex);
    ++s.epoch;
    s.max_stall     = max_stall;
    s.stalled_count = 0;
}

StalledResolverScope::~StalledResolverScope()
{
    ResolverState& s = state();
    {
        std::lock_guard lock(s.mutex);
        s.released_epoch = s.epoch;
    }
    s.changed.notify_all();
}

bool StalledResolverScope::supported()
{
#ifdef SLIC3R_TEST_STALLED_RESOLVER
    return true;
#else
    return false;
#endif
}

bool StalledResolverScope::wait_for_stall(std::chrono::milliseconds timeout) const
{
    ResolverState& s = state();
    std::unique_lock lock(s.mutex);
    return s.changed.wait_for(lock, timeout, [&s] { return s.stalled_count > 0; });
}

std::size_t StalledResolverScope::stalled_count() const
{
    ResolverState& s = state();
    std::lock_guard lock(s.mutex);
    return s.stalled_count;
}

} // namespace Tests

#ifdef SLIC3R_TEST_STALLED_RESOLVER

// Replaces the getaddrinfo() of the C library for the whole test executable. Every name but
// STALLED_HOST goes to the real one, LOOPBACK_HOST as 127.0.0.1.
extern "C" int getaddrinfo(
    const char* node,
    const char* service,
    const struct addrinfo* hints,
    struct addrinfo** result
)
{
    if (node != nullptr && std::strcmp(node, Tests::STALLED_HOST) == 0) {
        Tests::ResolverState& s = Tests::state();
        std::unique_lock lock(s.mutex);
        const std::uint64_t epoch = s.epoch;
        if (epoch != s.released_epoch) {
            ++s.stalled_count;
            s.changed.notify_all();
            s.changed
                .wait_for(lock, s.max_stall, [&s, epoch] { return s.released_epoch >= epoch; });
        }
        return EAI_NONAME;
    }

    using GetAddrInfo =
        int (*)(const char*, const char*, const struct addrinfo*, struct addrinfo**);
    static const GetAddrInfo real =
        reinterpret_cast<GetAddrInfo>(::dlsym(RTLD_NEXT, "getaddrinfo"));
    if (real == nullptr) {
        return EAI_SYSTEM;
    }
    if (node != nullptr && std::strcmp(node, Tests::LOOPBACK_HOST) == 0) {
        // An IPv4 address: no IPv6 lookup answers, as with a host that has only an A record.
        if (hints != nullptr && hints->ai_family == AF_INET6) {
            return EAI_NONAME;
        }
        return real("127.0.0.1", service, hints, result);
    }
    return real(node, service, hints, result);
}

#endif // SLIC3R_TEST_STALLED_RESOLVER
