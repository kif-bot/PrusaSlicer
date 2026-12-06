#pragma once

#include <boost/filesystem/path.hpp>

#include <string_view>
#include <system_error>

namespace Slic3r::Biz::Utils {

/**
 * @brief Replaces the content of @p path with @p content, so that @p path holds either its old or
 * its new content in full, even when the application or the system stops during the write.
 *
 * The content is written to a new temporary file `<name>.<pid>-<counter>.partial` in the directory
 * of @p path, flushed to the disk and renamed over @p path. When @p path is a symbolic link, the
 * file it points to is replaced (or created) and the link is kept. A file which exists and may not
 * be written (a read-only file) is not replaced.
 * - POSIX systems: rename() replaces the file atomically. The new file is created private and gets
 *   the permission bits (and, when allowed, the group) of the file it replaces before anything is
 *   written to it. A new file is private.
 * - macOS: the flush uses F_FULLFSYNC, because fsync() there does not reach the disk.
 * - Windows: MoveFileEx() with MOVEFILE_REPLACE_EXISTING, retried for up to 0.3 s while another
 *   process (an anti-virus, the file explorer) holds the file. It never removes or moves the old
 *   file first, but Windows does not guarantee that the replacement is atomic on every file system,
 *   so callers that cannot lose the file keep a backup.
 *
 * The new file is a new file of its folder: it does not keep an access control list, extended
 * attributes or the encryption the replaced file had on its own. Use it for files that need none.
 *
 * @return An empty error code on success. On failure @p path is left unchanged and the temporary
 * file is removed.
 */
std::error_code
write_file_atomically(const boost::filesystem::path& path, std::string_view content);

} // namespace Slic3r::Biz::Utils
