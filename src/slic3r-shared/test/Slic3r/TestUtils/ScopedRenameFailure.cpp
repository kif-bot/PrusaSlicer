#include "Slic3r/TestUtils/ScopedRenameFailure.hpp"

#ifdef __linux__

#include <cerrno>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string_view>

#include <dlfcn.h>

namespace {

struct Failure
{
    std::string folder;
    std::string name_suffix;
    int error{0};
    int count{0};
};

std::mutex g_mutex;
std::optional<Failure> g_failure;

} // namespace

// Takes the place of rename() of the C library, see ScopedRenameFailure.
extern "C" int rename(const char* from, const char* to) noexcept
{
    {
        const std::lock_guard lock{g_mutex};
        const boost::filesystem::path target{to};
        if (g_failure
            && target.parent_path().string() == g_failure->folder
            && target.filename().string().ends_with(g_failure->name_suffix))
        {
            ++g_failure->count;
            errno = g_failure->error;
            return -1;
        }
    }
    using Rename                  = int (*)(const char*, const char*);
    static const auto real_rename = reinterpret_cast<Rename>(::dlsym(RTLD_NEXT, "rename"));
    return real_rename(from, to);
}

namespace Tests {

ScopedRenameFailure::ScopedRenameFailure(
    const boost::filesystem::path& folder,
    std::string name_suffix,
    const int error
)
{
    const std::lock_guard lock{g_mutex};
    g_failure = Failure{folder.string(), std::move(name_suffix), error};
}

ScopedRenameFailure::~ScopedRenameFailure()
{
    const std::lock_guard lock{g_mutex};
    g_failure.reset();
}

int ScopedRenameFailure::failed_renames() const
{
    const std::lock_guard lock{g_mutex};
    return g_failure ? g_failure->count : 0;
}

} // namespace Tests

#endif
