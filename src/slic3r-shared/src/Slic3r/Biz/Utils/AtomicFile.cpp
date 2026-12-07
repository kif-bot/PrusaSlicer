#include "Slic3r/Biz/Utils/AtomicFile.hpp"

#include "Slic3r/Biz/AppInstance/AppInstanceUtils.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/convert.hpp>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <optional>
#include <string>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#include <aclapi.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/xattr.h>
#endif
#ifdef __APPLE__
#include <sys/acl.h>
#endif
#endif

namespace Slic3r::Biz::Utils {

namespace {

const std::string temporary_suffix{".partial"};

/// The longest start of the file name a temporary file name repeats, in bytes.
constexpr size_t max_temporary_name_start{32};

/**
 * @brief The start of the file name @p name a temporary file beside it is named after. Short, so
 * that the temporary file name fits where the file name fits: into the length limit of a file name
 * and, on Windows, of a path. Cut at a character boundary of UTF-8.
 */
std::string temporary_name_start(const std::string& name)
{
    if (name.size() <= max_temporary_name_start) {
        return name;
    }
    size_t size = max_temporary_name_start;
    // Not in the middle of a character: continuation bytes are 10xxxxxx.
    while (size > 0 && (static_cast<unsigned char>(name[size]) & 0xC0) == 0x80) {
        --size;
    }
    return name.substr(0, size);
}

std::error_code last_errno()
{
    return std::error_code(errno, std::generic_category());
}

#ifndef _WIN32
/**
 * @brief Writes the data of the open file @p descriptor through to the disk.
 */
std::error_code flush_descriptor_to_disk(const int descriptor)
{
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
    return {};
}
#endif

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
    return {};
#else
    return flush_descriptor_to_disk(fileno(file));
#endif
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
 * @brief Who may access a new file, before it gets the permissions of the file it replaces.
 */
enum class NewFileAccess
{
    Private, ///< Only the owner.
    Default ///< As any new file of the folder (POSIX: the process umask).
};

/**
 * @brief Creates a new temporary file beside @p path. Never opens an existing file, so that two
 * writers (two instances, or two computers sharing the folder) never share one.
 */
std::FILE* create_temporary(
    const boost::filesystem::path& path,
    boost::filesystem::path& temporary,
    [[maybe_unused]] const NewFileAccess access
)
{
    static std::atomic<unsigned> counter{0};
    for (int attempt = 0; attempt < 100; ++attempt) {
        const std::string suffix = "."
            + std::to_string(AppInstance::get_current_pid())
            + "-"
            + std::to_string(counter++)
            + temporary_suffix;
        std::string start = temporary_name_start(path.filename().string());
#ifdef _WIN32
        // Within the legacy path limit (MAX_PATH with the terminating null) whenever the folder
        // leaves room for the suffix: a deep folder gets a temporary name without the file name.
        if (boost::nowide::widen((path.parent_path() / (start + suffix)).string()).size()
            >= MAX_PATH)
        {
            start.clear();
        }
#endif
        temporary = path.parent_path() / (start + suffix);
#ifdef _WIN32
        // "x": fail when the file exists.
        std::FILE* file = boost::nowide::fopen(temporary.string().c_str(), "wbx");
#else
        // Fails when the file exists. Private (or as a new file of the folder) until it gets the
        // permissions of the file it replaces, see keep_permissions().
        const mode_t mode = access == NewFileAccess::Private ?
            S_IRUSR | S_IWUSR :
            S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH;
        const int descriptor =
            ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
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
 * @brief Gives the new file @p file the access control list of the file @p path it replaces, or
 * none when that file has none, before anything is written to it. The replacement thus grants
 * nobody else access, also nobody the folder grants access to new files. A new file keeps the
 * access control list it got from its folder, as a file created in place would. Linux: the POSIX
 * access control list. macOS: the extended access control list. Windows: see
 * keeps_access_when_renamed().
 */
std::error_code keep_access_control_list(
    [[maybe_unused]] std::FILE* file,
    [[maybe_unused]] const boost::filesystem::path& path
)
{
#if defined(__linux__)
    constexpr const char* name = "system.posix_acl_access";
    const ssize_t size         = ::getxattr(path.c_str(), name, nullptr, 0);
    if (size < 0) {
        if (errno == ENOENT || errno == ENOTSUP) {
            return {};
        }
        if (errno != ENODATA) {
            return last_errno();
        }
        // The replaced file has none: an access control list inherited from the folder must go.
        if (::fremovexattr(fileno(file), name) != 0 && errno != ENODATA && errno != ENOTSUP) {
            return last_errno();
        }
        return {};
    }
    std::string value(static_cast<size_t>(size), '\0');
    const ssize_t read = ::getxattr(path.c_str(), name, value.data(), value.size());
    if (read < 0) {
        return last_errno();
    }
    if (::fsetxattr(fileno(file), name, value.data(), static_cast<size_t>(read), 0) != 0) {
        return last_errno();
    }
#elif defined(__APPLE__)
    struct stat status;
    if (::stat(path.c_str(), &status) != 0) {
        return {};
    }
    // Without an access control list, acl_get_file() fails with ENOENT: the replacement gets an
    // empty one, which removes the entries it inherited from the folder.
    acl_t acl = ::acl_get_file(path.c_str(), ACL_TYPE_EXTENDED);
    if (acl == nullptr) {
        if (errno == ENOTSUP) {
            return {};
        }
        if (errno != ENOENT) {
            return last_errno();
        }
        acl = ::acl_init(0);
        if (acl == nullptr) {
            return last_errno();
        }
    }
    std::error_code error;
    if (::acl_set_fd_np(fileno(file), acl, ACL_TYPE_EXTENDED) != 0 && errno != ENOTSUP) {
        error = last_errno();
    }
    ::acl_free(acl);
    return error;
#endif
    return {};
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

#ifdef _WIN32
/**
 * @brief The owner and the entries of the discretionary access control list of @p path, as bytes
 * to compare.
 * @return false when they cannot be read.
 */
bool access_entries(const std::wstring& path, std::string& entries)
{
    PSID owner                      = nullptr;
    PACL dacl                       = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (::GetNamedSecurityInfoW(
            path.c_str(),
            SE_FILE_OBJECT,
            OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
            &owner,
            nullptr,
            &dacl,
            nullptr,
            &descriptor
        )
        != ERROR_SUCCESS)
    {
        return false;
    }
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision                      = 0;
    ::GetSecurityDescriptorControl(descriptor, &control, &revision);
    entries = owner != nullptr && ::IsValidSid(owner) ?
        std::string(static_cast<const char*>(owner), ::GetLengthSid(owner)) :
        std::string("no owner");
    entries += (control & SE_DACL_PROTECTED) != 0 ? "protected:" : "inherits:";
    if (dacl == nullptr) {
        entries += "null";
    } else {
        for (DWORD index = 0; index < dacl->AceCount; ++index) {
            void* entry = nullptr;
            if (::GetAce(dacl, index, &entry)) {
                entries.append(
                    static_cast<const char*>(entry),
                    static_cast<ACE_HEADER*>(entry)->AceSize
                );
            }
        }
    }
    ::LocalFree(descriptor);
    return true;
}

/**
 * @brief Whether the file @p path has no other names (hard links). False when it cannot be told.
 */
bool has_one_name(const std::wstring& path)
{
    const HANDLE handle = ::CreateFileW(
        path.c_str(),
        0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION information;
    const bool one =
        ::GetFileInformationByHandle(handle, &information) && information.nNumberOfLinks <= 1;
    ::CloseHandle(handle);
    return one;
}
#endif

/**
 * @brief Writes the file @p path, which a writer has written in place and closed, through to the
 * disk. Best effort, as the write in place before never flushed: opened for writing only, without
 * truncating or creating it, so that a file the user may write but not read is no failure.
 */
void flush_in_place(const boost::filesystem::path& path)
{
#ifdef _WIN32
    const HANDLE handle = ::CreateFileW(
        boost::nowide::widen(path.string()).c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (handle != INVALID_HANDLE_VALUE) {
        ::FlushFileBuffers(handle);
        ::CloseHandle(handle);
    }
#else
    const int descriptor = ::open(path.c_str(), O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (descriptor != -1) {
        [[maybe_unused]] const std::error_code ignored = flush_descriptor_to_disk(descriptor);
        ::close(descriptor);
    }
#endif
}

/**
 * @brief Whether the new file @p temporary (open as @p file) can be renamed over the file @p path
 * without changing who may access it or which names it has. When not, the file is written in place
 * as before, not atomically.
 *
 * POSIX: the owner and the group of the new file are those of @p path (only the superuser may give
 * a file to another user, only a member to another group), and @p path has no other names (hard
 * links). Windows: @p path is not encrypted, has no hard links, and the new file got the same owner
 * and the same access control list from the folder as @p path has (none of its own entries,
 * nothing changed since); or the volume has no access control lists (FAT32).
 */
bool keeps_access_when_renamed(
    [[maybe_unused]] std::FILE* file,
    [[maybe_unused]] const boost::filesystem::path& temporary,
    const boost::filesystem::path& path
)
{
#ifdef _WIN32
    const std::wstring wide_path = boost::nowide::widen(path.string());
    const DWORD attributes       = ::GetFileAttributesW(wide_path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        // A new file: it gets the access the folder gives to new files, as in place.
        return true;
    }
    if ((attributes & FILE_ATTRIBUTE_ENCRYPTED) != 0 || !has_one_name(wide_path)) {
        return false;
    }
    wchar_t volume[MAX_PATH + 1];
    DWORD flags = 0;
    if (::GetVolumePathNameW(wide_path.c_str(), volume, MAX_PATH + 1)
        && ::GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0)
        && (flags & FILE_PERSISTENT_ACLS) == 0)
    {
        return true;
    }
    std::string replaced;
    std::string replacement;
    return access_entries(wide_path, replaced)
        && access_entries(boost::nowide::widen(temporary.string()), replacement)
        && replaced == replacement;
#else
    struct stat replaced;
    struct stat replacement;
    if (::stat(path.c_str(), &replaced) != 0) {
        return true;
    }
    if (::fstat(fileno(file), &replacement) != 0) {
        return false;
    }
    return replaced.st_uid == replacement.st_uid
        && replaced.st_gid == replacement.st_gid
        && replaced.st_nlink <= 1;
#endif
}

std::error_code write_temporary(
    const boost::filesystem::path& path,
    std::string_view content,
    boost::filesystem::path& temporary
)
{
    std::FILE* file = create_temporary(path, temporary, NewFileAccess::Private);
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
 * @brief Writes the file @p path, which another writer has closed, through to the disk.
 */
std::error_code flush_file_to_disk(const boost::filesystem::path& path)
{
    // Opened for writing: Windows flushes only a file open for writing. "r+b" does not truncate it.
    std::FILE* file = boost::nowide::fopen(path.string().c_str(), "r+b");
    if (file == nullptr) {
        return last_errno();
    }
    std::error_code error = flush_to_disk(file);
    if (std::fclose(file) != 0 && !error) {
        error = last_errno();
    }
    return error;
}

/**
 * @brief Lets the owner read and write the new file @p file, which another writer opens again by its
 * path. A umask without the owner's write permission creates a read-only file, which a writer
 * creating the file in place still writes through the descriptor it created it with.
 * @param final_mode The permissions to give the file once it is written, set when they differ.
 */
std::error_code allow_owner_to_write(
    [[maybe_unused]] std::FILE* file,
    [[maybe_unused]] std::optional<unsigned>& final_mode
)
{
#ifndef _WIN32
    struct stat status;
    if (::fstat(fileno(file), &status) != 0) {
        return last_errno();
    }
    const mode_t mode  = status.st_mode & 07777;
    const mode_t owner = S_IRUSR | S_IWUSR;
    if ((mode & owner) != owner) {
        if (::fchmod(fileno(file), mode | owner) != 0) {
            return last_errno();
        }
        final_mode = mode;
    }
#endif
    return {};
}

std::error_code set_final_mode(
    [[maybe_unused]] const boost::filesystem::path& path,
    [[maybe_unused]] const std::optional<unsigned>& mode
)
{
#ifndef _WIN32
    if (mode && ::chmod(path.c_str(), static_cast<mode_t>(*mode)) != 0) {
        return last_errno();
    }
#endif
    return {};
}

void remove_temporary(const boost::filesystem::path& temporary)
{
    if (!temporary.empty()) {
        boost::system::error_code ignored;
        boost::filesystem::remove(temporary, ignored);
    }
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

/**
 * @brief Whether @p path is a device, a named pipe or a socket, which a renamed file would replace.
 * Written in place, as before: the data goes to the device or to the reader of the pipe.
 */
bool is_written_through(const boost::filesystem::path& path)
{
    namespace fs = boost::filesystem;
    boost::system::error_code error;
    const fs::file_type type = fs::status(path, error).type();
    return type == fs::block_file
        || type == fs::character_file
        || type == fs::fifo_file
        || type == fs::socket_file;
}

/**
 * @brief Whether @p path is a folder, which is no file to write, so that it is not replaced.
 */
bool is_folder(const boost::filesystem::path& path)
{
    boost::system::error_code error;
    return boost::filesystem::is_directory(path, error);
}

/**
 * @brief Writes @p content into the device or named pipe @p path, see is_written_through().
 */
std::error_code write_through(const boost::filesystem::path& path, const std::string_view content)
{
    std::FILE* file = boost::nowide::fopen(path.string().c_str(), "wb");
    if (file == nullptr) {
        return last_errno();
    }
    std::error_code error;
    if (std::fwrite(content.data(), 1, content.size(), file) != content.size()) {
        error = last_errno();
    }
    if (std::fclose(file) != 0 && !error) {
        error = last_errno();
    }
    return error;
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
    if (is_folder(target)) {
        return std::make_error_code(std::errc::is_a_directory);
    }
    if (is_written_through(target)) {
        // Fails at once, as before, when nobody reads the named pipe, instead of waiting for a reader.
        if (const std::error_code error = check_writable(target)) {
            return error;
        }
        return write_through(target, content);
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
        remove_temporary(temporary);
        return error;
    }
    flush_directory(target.parent_path());
    return {};
}

std::error_code write_file_atomically_with(
    const boost::filesystem::path& path,
    const std::function<void(const boost::filesystem::path& temporary)>& write
)
{
    boost::filesystem::path target;
    if (const std::error_code error = resolve_link(path, target)) {
        return error;
    }
    if (is_folder(target)) {
        return std::make_error_code(std::errc::is_a_directory);
    }
    if (is_written_through(target)) {
        // Fails at once, as before, when nobody reads the named pipe, instead of waiting for a reader.
        if (const std::error_code error = check_writable(target)) {
            return error;
        }
        // As before; nothing to flush.
        write(target);
        return {};
    }

    if (const std::error_code error = check_writable(target)) {
        return error;
    }

    boost::filesystem::path temporary;
    std::FILE* file = create_temporary(target, temporary, NewFileAccess::Default);
    if (file == nullptr) {
        return last_errno();
    }
    std::error_code error = keep_access_control_list(file, target);
    if (!error) {
        error = keep_permissions(file, target);
    }
    if (!error && !keeps_access_when_renamed(file, temporary, target)) {
        // Nothing is written into the temporary file yet. In place, as before: a failure may leave
        // a partly written file.
        std::fclose(file);
        remove_temporary(temporary);
        write(target);
        flush_in_place(target);
        return {};
    }
    std::optional<unsigned> final_mode;
    if (!error) {
        error = allow_owner_to_write(file, final_mode);
    }
    if (std::fclose(file) != 0 && !error) {
        error = last_errno();
    }
    if (!error) {
        try {
            write(temporary);
        } catch (...) {
            remove_temporary(temporary);
            throw;
        }
        error = flush_file_to_disk(temporary);
    }
    if (!error) {
        error = set_final_mode(temporary, final_mode);
    }
    if (!error) {
        error = replace_file(temporary, target);
    }
    if (error) {
        remove_temporary(temporary);
        return error;
    }
    flush_directory(target.parent_path());
    return {};
}

} // namespace Slic3r::Biz::Utils
