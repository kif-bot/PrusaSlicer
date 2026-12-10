#pragma once

#include <boost/filesystem/path.hpp>

#include <functional>
#include <string_view>
#include <system_error>

namespace Slic3r::Biz::Utils {

/**
 * @brief Sets @p target to the file which the link @p path points to, following a chain of links,
 * as the functions below do before they replace a file. Unlike canonical(), it also resolves a link
 * to a file which does not exist yet. @p path itself when it is no link.
 *
 * A caller which locks the resulting file and then writes it with the functions below resolves
 * the path twice: it assumes that the path does not change into another link meanwhile, which
 * only a change of the folder outside the application (moving a profile, say) would do.
 * @return An error when a link cannot be read, or when a file on the way cannot be checked (a
 * folder which may not be searched, say); none for a file which does not exist.
 */
std::error_code resolve_link(const boost::filesystem::path& path, boost::filesystem::path& target);

/**
 * @brief Replaces the content of @p path with @p content, so that @p path holds either its old or
 * its new content in full, even when the application or the system stops during the write.
 *
 * The content is written to a new temporary file `<name>.<pid>-<counter>.partial` in the directory
 * of @p path, flushed to the disk and renamed over @p path. When @p path is a symbolic link, the
 * file it points to is replaced (or created) and the link is kept. A file which exists and may not
 * be written (a read-only file) is not replaced, nor is a folder. A device, a named pipe or a
 * socket is written in place, as a writer without this function would: a renamed file would
 * replace it. A named pipe nobody reads fails at once (ENXIO) instead of waiting for a reader.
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

/**
 * @brief Whether the content written by write_file_atomically_with() must never be readable by
 * others, also not for a moment.
 */
enum class ContentSecrecy
{
    /// A project or a setting: replaced atomically wherever a rename keeps who may access the file.
    Ordinary,
    /// Credentials (a physical printer): never written into a new file which others could open from
    /// its creation, and written in place, as before, when the folder allows no new files.
    Secret,
};

/**
 * @brief As write_file_atomically() above, for content which @p write writes into the file at the
 * path it gets (an empty temporary file beside @p path), for example a zip archive.
 *
 * Unlike above, the result has the access rights a file written in place would have:
 * - a new file gets those of any new file of its folder (POSIX: the umask, an inherited access
 *   control list);
 * - a replaced file keeps its permission bits and its access control list (Linux: POSIX, macOS:
 *   extended), or none. The temporary file gets them before the content is written, and on
 *   POSIX systems is private until then. Other extended attributes, and alternate data streams
 *   on Windows, are not kept.
 *
 * Only when a rename cannot keep who may access the file, or its other names, @p write writes
 * the file itself in place, as a writer without this function would, and a failure may leave a
 * partly written file.
 * - Told before any file is created, so written in place also in a folder which allows no new
 *   files: POSIX: the file belongs to another user, or to a group the process cannot give a file
 *   to, or has hard links. Windows: the file is encrypted or has hard links.
 * - Told once the temporary file exists, so such a file in a folder which allows no new files is
 *   not written (except as below): Windows: the owner or the access control list of the file is not
 *   the one the temporary file got from the folder (another owner, entries of its own), or they
 *   cannot be read, or the folder encrypts new files and the file is not encrypted. A volume
 *   without access control lists (FAT32) is always written atomically.
 * - With ContentSecrecy::Secret only: macOS: the access control list of the folder gives new files
 *   access (an inherited allow entry), or cannot be read, since such an entry would let others open
 *   the temporary file before it gets the access rights of the file; told before any file is
 *   created. Any system: the file exists, may be written and is a regular file, but the folder
 *   allows no new files (creating the temporary file fails with EACCES, EPERM or EROFS).
 *
 * @param write Writes the content into the file at the path it gets, an empty temporary file, or
 * in the case above @p path itself (to be truncated). Reports a failure by throwing: the exception
 * passes on to the caller and the temporary file is removed. @p path is then left unchanged,
 * except when it was written in place.
 * @param secrecy ContentSecrecy::Secret for content others must never read, see above.
 * @return An empty error code on success. On failure the temporary file is removed and @p path is
 * left unchanged.
 */
std::error_code write_file_atomically_with(
    const boost::filesystem::path& path,
    const std::function<void(const boost::filesystem::path& temporary)>& write,
    ContentSecrecy secrecy = ContentSecrecy::Ordinary
);

/**
 * @brief Whether @p name is the name of a temporary file which the functions above write beside a
 * file, `<start of the file name>.<process id>-<counter>.partial`, the start being at most 32 bytes
 * long, or empty. Such a file is left behind only
 * when the application or the system stopped during a write, so a reader of all the files of a
 * folder skips it.
 */
bool is_temporary_file_name(std::string_view name);

} // namespace Slic3r::Biz::Utils
