#include "Slic3r/TestUtils/ScopedRenameFailure.hpp"

#ifdef __linux__

#include <cerrno>
#include <cstdio>
#include <functional>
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

struct BeforeRename
{
    std::string folder;
    std::string name_part;
    std::function<void()> action;
    bool has_run{false};
};

std::mutex g_mutex;
std::optional<Failure> g_failure;
std::optional<BeforeRename> g_before_rename;

} // namespace

// Takes the place of rename() of the C library, see ScopedRenameFailure and ScopedBeforeRename.
extern "C" int rename(const char* from, const char* to) noexcept
{
    std::function<void()> action;
    {
        const std::lock_guard lock{g_mutex};
        const boost::filesystem::path target{to};
        if (g_before_rename
            && !g_before_rename->has_run
            && target.parent_path().string() == g_before_rename->folder
            && target.filename().string().find(g_before_rename->name_part) != std::string::npos)
        {
            g_before_rename->has_run = true;
            action                   = g_before_rename->action;
        }
    }
    if (action) {
        // Not under the mutex: the action may rename files itself.
        try {
            action();
        } catch (...) {
            // The test checks what the action did; the rename goes on.
        }
    }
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

ScopedBeforeRename::ScopedBeforeRename(
    const boost::filesystem::path& folder,
    std::string name_part,
    std::function<void()> action
)
{
    const std::lock_guard lock{g_mutex};
    g_before_rename = BeforeRename{folder.string(), std::move(name_part), std::move(action)};
}

ScopedBeforeRename::~ScopedBeforeRename()
{
    const std::lock_guard lock{g_mutex};
    g_before_rename.reset();
}

bool ScopedBeforeRename::has_run() const
{
    const std::lock_guard lock{g_mutex};
    return g_before_rename && g_before_rename->has_run;
}

} // namespace Tests

#endif
