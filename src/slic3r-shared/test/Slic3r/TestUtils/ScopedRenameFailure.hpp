#pragma once

#ifdef __linux__

#include <boost/filesystem/path.hpp>

#include <functional>
#include <string>

namespace Tests {

/**
 * @brief Makes rename() fail with @p error for each target in the folder @p folder whose file name
 * ends with @p name_suffix, for the lifetime of the object, as a file system which refuses the
 * rename would (on Windows, a folder which lets the user create and write files but not delete
 * them). Other renames, also those of other tests or threads into other folders, work as usual.
 *
 * Linux only: the test program defines rename(), which takes the place of the one of the C
 * library for the whole program and calls it for the other renames.
 */
class ScopedRenameFailure final
{
public:
    ScopedRenameFailure(const boost::filesystem::path& folder, std::string name_suffix, int error);
    ~ScopedRenameFailure();

    ScopedRenameFailure(const ScopedRenameFailure&)            = delete;
    ScopedRenameFailure& operator=(const ScopedRenameFailure&) = delete;

    /// The number of renames which failed so far.
    int failed_renames() const;
};

/**
 * @brief Runs @p action once, just before the first rename() into the folder @p folder whose
 * target file name contains @p name_part, for the lifetime of the object; then that rename goes
 * on. Lets a test run another writer of a file between the read of the file and its move. The
 * action runs on the thread of the rename, and renames made by the action itself go on as usual.
 * An exception of the action is ignored, so a test checks with has_run() and its own state.
 *
 * Linux only, through the rename() of the test program, see ScopedRenameFailure.
 */
class ScopedBeforeRename final
{
public:
    ScopedBeforeRename(
        const boost::filesystem::path& folder,
        std::string name_part,
        std::function<void()> action
    );
    ~ScopedBeforeRename();

    ScopedBeforeRename(const ScopedBeforeRename&)            = delete;
    ScopedBeforeRename& operator=(const ScopedBeforeRename&) = delete;

    /// Whether the action has run.
    bool has_run() const;
};

} // namespace Tests

#endif
