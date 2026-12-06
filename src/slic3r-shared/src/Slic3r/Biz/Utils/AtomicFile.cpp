#include "Slic3r/Biz/Utils/AtomicFile.hpp"

#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/convert.hpp>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <string>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Slic3r::Biz::Utils {

namespace {

const std::string temporary_suffix{".partial"};

std::error_code last_errno()
{
    return std::error_code(errno, std::generic_category());
}

/**
 * @brief Writes the buffered data of @p file through to the disk.
 */
std::error_code flush_to_disk(std::FILE* file)
{
    if (std::fflush(file) != 0) {
        return last_errno();
    }
#ifdef _WIN32
    if (_commit(_fileno(file)) != 0) {
        return last_errno();
    }
#else
    const int descriptor = fileno(file);
#ifdef __APPLE__
    // fsync() on macOS only hands the data to the drive, F_FULLFSYNC waits until it is stored.
    // Some file systems (network shares) do not support F_FULLFSYNC, fsync() is the best there.
    if (fcntl(descriptor, F_FULLFSYNC) == 0) {
        return {};
    }
#endif
    if (fsync(descriptor) != 0) {
        return last_errno();
    }
#endif
    return {};
}

/**
 * @brief Flushes the directory entry of a renamed file, so that the rename survives a power loss.
 * Best effort: some file systems cannot open or flush a directory.
 */
void flush_directory([[maybe_unused]] const boost::filesystem::path& directory)
{
#ifndef _WIN32
    const int descriptor = open(directory.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor != -1) {
        fsync(descriptor);
        close(descriptor);
    }
#endif
}

/**
 * @brief Creates a new temporary file beside @p path. Never opens an existing file, so that two
 * writers (two instances, or two computers sharing the folder) never share one.
 */
std::FILE* create_temporary(const boost::filesystem::path& path, boost::filesystem::path& temporary)
{
    static std::atomic<unsigned> counter{0};
    for (int attempt = 0; attempt < 100; ++attempt) {
        temporary = path.parent_path()
            / (path.filename().string()
               + "."
               + std::to_string(AppInstance::get_current_pid())
               + "-"
               + std::to_string(counter++)
               + temporary_suffix);
#ifdef _WIN32
        // "x": fail when the file exists.
        std::FILE* file = boost::nowide::fopen(temporary.string().c_str(), "wbx");
#else
        // Fails when the file exists. Private until it gets the permissions of the file it
        // replaces, see keep_permissions().
        const int descriptor =
            ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
        std::FILE* file = descriptor == -1 ? nullptr : ::fdopen(descriptor, "wb");
        if (descriptor != -1 && file == nullptr) {
            const int error = errno;
            ::close(descriptor);
            ::unlink(temporary.c_str());
            errno = error;
        }
#endif
        if (file != nullptr || errno != EEXIST) {
            return file;
        }
    }
    return nullptr;
}

/**
 * @brief Gives the new file @p file the permissions and the group of the file @p path it replaces,
 * before anything is written to it, so that a private file stays private. A new file stays private. On
 * Windows, the new file gets the access rights the folder gives to new files.
 */
std::error_code keep_permissions(
    [[maybe_unused]] std::FILE* file,
    [[maybe_unused]] const boost::filesystem::path& path
)
{
#ifndef _WIN32
    struct stat status;
    if (::stat(path.c_str(), &status) != 0) {
        return {};
    }
    // The group of a settings file shared by several accounts stays. Best effort: only a member
    // of the group may give it to a file.
    [[maybe_unused]] const int ignored =
        ::fchown(fileno(file), static_cast<uid_t>(-1), status.st_gid);
    // After the group: changing it may clear the set-group-ID bit.
    if (::fchmod(fileno(file), status.st_mode & 07777) != 0) {
        return last_errno();
    }
#endif
    return {};
}

/**
 * @brief Fails when @p path exists and may not be written, as opening it for writing in place
 * would. A read-only file stays unchanged, although its folder allows replacing it. On Windows,
 * MoveFileEx() does not replace a read-only file.
 */
std::error_code check_writable([[maybe_unused]] const boost::filesystem::path& path)
{
#ifndef _WIN32
    // Without O_TRUNC, so the file is not changed. O_NONBLOCK: a named pipe does not block.
    const int descriptor = ::open(path.c_str(), O_WRONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (descriptor == -1) {
        return errno == ENOENT ? std::error_code{} : last_errno();
    }
    ::close(descriptor);
#endif
    return {};
}

std::error_code write_temporary(
    const boost::filesystem::path& path,
    std::string_view content,
    boost::filesystem::path& temporary
)
{
    std::FILE* file = create_temporary(path, temporary);
    if (file == nullptr) {
        const std::error_code error = last_errno();
        temporary.clear();
        return error;
    }
    std::error_code error = keep_permissions(file, path);
    if (!error
        && !content.empty()
        && std::fwrite(content.data(), 1, content.size(), file) != content.size())
    {
        error = last_errno();
    }
    if (!error) {
        error = flush_to_disk(file);
    }
    if (std::fclose(file) != 0 && !error) {
        error = last_errno();
    }
    return error;
}

/**
 * @brief Replaces @p to by @p from. Either @p to has the new content afterwards, or it is left as
 * it was: the old file is never removed or moved away first.
 */
std::error_code replace_file(const boost::filesystem::path& from, const boost::filesystem::path& to)
{
#ifdef _WIN32
    const std::wstring wide_from = boost::nowide::widen(from.string());
    const std::wstring wide_to   = boost::nowide::widen(to.string());
    // An anti-virus or the file explorer may hold the target open for a moment, retry then. Not
    // much longer: a file which cannot be replaced at all (read-only) must not block the caller.
    for (int attempt = 0; attempt < 30; ++attempt) {
        if (::MoveFileExW(
                wide_from.c_str(),
                wide_to.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
            ))
        {
            return {};
        }
        const DWORD error = ::GetLastError();
        if (error != ERROR_ACCESS_DENIED
            && error != ERROR_SHARING_VIOLATION
            && error != ERROR_LOCK_VIOLATION)
        {
            return std::error_code(static_cast<int>(error), std::system_category());
        }
        ::Sleep(10);
    }
    return std::make_error_code(std::errc::permission_denied);
#else
    // rename() replaces the target atomically.
    if (boost::nowide::rename(from.string().c_str(), to.string().c_str()) != 0) {
        return last_errno();
    }
    return {};
#endif
}

/**
 * @brief The file a link at @p path points to, following a chain of links. Unlike canonical(), it
 * also resolves a link to a file which does not exist yet. @p path itself when it is no link.
 */
std::error_code resolve_link(const boost::filesystem::path& path, boost::filesystem::path& target)
{
    namespace fs = boost::filesystem;
    target       = path;
    for (int depth = 0; depth < 40; ++depth) {
        boost::system::error_code error;
        if (!fs::is_symlink(target, error)) {
            return {};
        }
        const fs::path link = fs::read_symlink(target, error);
        if (error) {
            return std::error_code(error.value(), std::generic_category());
        }
        target = link.is_absolute() ? link : target.parent_path() / link;
    }
    return std::make_error_code(std::errc::too_many_symbolic_link_levels);
}

} // namespace

std::error_code write_file_atomically(const boost::filesystem::path& path, std::string_view content)
{
    // A link to the file (a settings file shared by a link, say) stays a link: the file it points
    // to is replaced, or created when it does not exist yet.
    boost::filesystem::path target;
    if (const std::error_code error = resolve_link(path, target)) {
        return error;
    }

    if (const std::error_code error = check_writable(target)) {
        return error;
    }

    boost::filesystem::path temporary;
    std::error_code error = write_temporary(target, content, temporary);
    if (!error) {
        error = replace_file(temporary, target);
    }
    if (error) {
        if (!temporary.empty()) {
            boost::system::error_code ignored;
            boost::filesystem::remove(temporary, ignored);
        }
        return error;
    }
    flush_directory(target.parent_path());
    return {};
}

} // namespace Slic3r::Biz::Utils
