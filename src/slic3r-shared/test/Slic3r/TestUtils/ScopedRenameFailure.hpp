#pragma once

#ifdef __linux__

#include <string>

namespace Tests {

/**
 * @brief Makes rename() fail with @p error for each target whose name ends with @p target_suffix,
 * for the lifetime of the object, as a file system which refuses the rename would (on Windows, a
 * folder which lets the user create and write files but not delete them). Other renames work as
 * usual.
 *
 * Linux only: the test program defines rename(), which takes the place of the one of the C
 * library for the whole program and calls it for the other renames.
 */
class ScopedRenameFailure final
{
public:
    ScopedRenameFailure(std::string target_suffix, int error);
    ~ScopedRenameFailure();

    ScopedRenameFailure(const ScopedRenameFailure&)            = delete;
    ScopedRenameFailure& operator=(const ScopedRenameFailure&) = delete;

    /// The number of renames which failed so far.
    int failed_renames() const;
};

} // namespace Tests

#endif
