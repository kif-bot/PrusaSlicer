#include "Slic3r/App/CLI/OutputFileReservations.hpp"

#include "Slic3r/Log.hpp"

#include <optional>
#include <utility>

#include <boost/filesystem/operations.hpp>
#include <boost/system/error_code.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace fs = boost::filesystem;

namespace Slic3r::App::CLI {

/**
 * @brief An empty file created by a reservation, removed when it is destroyed unless its name
 * names another file by then, or the file was written. The file is not kept open, only its
 * identity is kept.
 */
class OutputFileReservations::CreatedFile final
{
public:
    enum class CreateResult
    {
        Created,
        Exists,
        Failed
    };

    /**
     * @brief Creates an empty file at @p path, unless the file system has an entry of that name
     * already (O_CREAT | O_EXCL, CREATE_NEW).
     */
    static CreateResult create(
        const fs::path& path,
        std::unique_ptr<CreatedFile>& created,
        boost::system::error_code& error
    );

    ~CreatedFile();

    CreatedFile(const CreatedFile&)            = delete;
    CreatedFile& operator=(const CreatedFile&) = delete;
    CreatedFile(CreatedFile&&)                 = delete;
    CreatedFile& operator=(CreatedFile&&)      = delete;

private:
#ifdef _WIN32
    CreatedFile(fs::path path, const BY_HANDLE_FILE_INFORMATION& identity) :
        m_path(std::move(path)),
        m_volume(identity.dwVolumeSerialNumber),
        m_index_high(identity.nFileIndexHigh),
        m_index_low(identity.nFileIndexLow)
    {}

    fs::path m_path;
    DWORD m_volume;
    DWORD m_index_high;
    DWORD m_index_low;
#else
    CreatedFile(fs::path path, const struct stat& identity) :
        m_path(std::move(path)),
        m_device(identity.st_dev),
        m_inode(identity.st_ino)
    {}

    fs::path m_path;
    dev_t m_device;
    ino_t m_inode;
#endif
};

#ifdef _WIN32

namespace {

/**
 * @brief Opens the directory entry @p path itself, without following a symbolic link or another
 * reparse point it names.
 */
HANDLE open_entry(const fs::path& path, const DWORD access)
{
    return ::CreateFileW(
        path.c_str(),
        access,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
        nullptr
    );
}

} // namespace

OutputFileReservations::CreatedFile::CreateResult OutputFileReservations::CreatedFile::create(
    const fs::path& path,
    std::unique_ptr<CreatedFile>& created,
    boost::system::error_code& error
)
{
    const HANDLE handle = ::CreateFileW(
        path.c_str(),
        FILE_READ_ATTRIBUTES | DELETE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD last_error = ::GetLastError();
        if (last_error == ERROR_FILE_EXISTS || last_error == ERROR_ALREADY_EXISTS) {
            return CreateResult::Exists;
        }
        error.assign(static_cast<int>(last_error), boost::system::system_category());
        return CreateResult::Failed;
    }

    BY_HANDLE_FILE_INFORMATION identity{};
    if (!::GetFileInformationByHandle(handle, &identity)) {
        // Without its identity, the file cannot be told apart from a file replacing it. It is
        // removed right away through its handle.
        error.assign(static_cast<int>(::GetLastError()), boost::system::system_category());
        FILE_DISPOSITION_INFO disposition{TRUE};
        ::SetFileInformationByHandle(
            handle,
            FileDispositionInfo,
            &disposition,
            sizeof(disposition)
        );
        ::CloseHandle(handle);
        return CreateResult::Failed;
    }
    ::CloseHandle(handle);
    created.reset(new CreatedFile(path, identity));
    return CreateResult::Created;
}

OutputFileReservations::CreatedFile::~CreatedFile()
{
    // The name is compared and removed through one handle, so no other file can be removed.
    const HANDLE handle = open_entry(m_path, FILE_READ_ATTRIBUTES | DELETE);
    BY_HANDLE_FILE_INFORMATION current{};
    if (handle != INVALID_HANDLE_VALUE
        && ::GetFileInformationByHandle(handle, &current)
        && (current.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            == 0
        && current.dwVolumeSerialNumber == m_volume
        && current.nFileIndexHigh == m_index_high
        && current.nFileIndexLow == m_index_low
        && current.nFileSizeHigh == 0
        && current.nFileSizeLow == 0)
    {
        FILE_DISPOSITION_INFO disposition{TRUE};
        if (!::SetFileInformationByHandle(
                handle,
                FileDispositionInfo,
                &disposition,
                sizeof(disposition)
            ))
        {
            SPDLOG_WARN(
                "Cannot remove the output file {}: error {}",
                m_path.string(),
                ::GetLastError()
            );
        }
    } else {
        SPDLOG_WARN(
            "The output file {} was replaced or written meanwhile, it is kept",
            m_path.string()
        );
    }
    if (handle != INVALID_HANDLE_VALUE) {
        ::CloseHandle(handle);
    }
}

namespace {

/**
 * @brief Tells whether the directory entries @p first and @p second are one entry, without
 * following the symbolic links they are.
 */
bool same_entry(const fs::path& first, const fs::path& second, boost::system::error_code& error)
{
    BY_HANDLE_FILE_INFORMATION identities[2]{};
    const fs::path* const paths[2] = {&first, &second};
    for (int index = 0; index < 2; ++index) {
        const HANDLE handle = open_entry(*paths[index], FILE_READ_ATTRIBUTES);
        if (handle == INVALID_HANDLE_VALUE) {
            error.assign(static_cast<int>(::GetLastError()), boost::system::system_category());
            return false;
        }
        const bool queried = ::GetFileInformationByHandle(handle, &identities[index]);
        if (!queried) {
            error.assign(static_cast<int>(::GetLastError()), boost::system::system_category());
        }
        ::CloseHandle(handle);
        if (!queried) {
            return false;
        }
    }
    return identities[0].dwVolumeSerialNumber == identities[1].dwVolumeSerialNumber
        && identities[0].nFileIndexHigh == identities[1].nFileIndexHigh
        && identities[0].nFileIndexLow == identities[1].nFileIndexLow;
}

} // namespace

#else

OutputFileReservations::CreatedFile::CreateResult OutputFileReservations::CreatedFile::create(
    const fs::path& path,
    std::unique_ptr<CreatedFile>& created,
    boost::system::error_code& error
)
{
    int file_descriptor = -1;
    do {
        file_descriptor = ::open(path.c_str(), O_RDONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    } while (file_descriptor < 0 && errno == EINTR);
    if (file_descriptor < 0) {
        if (errno == EEXIST) {
            return CreateResult::Exists;
        }
        error.assign(errno, boost::system::system_category());
        return CreateResult::Failed;
    }

    struct stat identity{};
    if (::fstat(file_descriptor, &identity) != 0) {
        // Without its identity, the file cannot be told apart from a file replacing it. It is
        // removed right away, nothing could have replaced it yet.
        error.assign(errno, boost::system::system_category());
        ::unlink(path.c_str());
        ::close(file_descriptor);
        return CreateResult::Failed;
    }
    ::close(file_descriptor);
    created.reset(new CreatedFile(path, identity));
    return CreateResult::Created;
}

OutputFileReservations::CreatedFile::~CreatedFile()
{
    struct stat current{};
    if (::lstat(m_path.c_str(), &current) == 0
        && S_ISREG(current.st_mode)
        && current.st_dev == m_device
        && current.st_ino == m_inode
        && current.st_size == 0)
    {
        if (::unlink(m_path.c_str()) != 0) {
            SPDLOG_WARN(
                "Cannot remove the output file {}: {}",
                m_path.string(),
                boost::system::error_code(errno, boost::system::system_category()).message()
            );
        }
    } else {
        SPDLOG_WARN(
            "The output file {} was replaced or written meanwhile, it is kept",
            m_path.string()
        );
    }
}

namespace {

/**
 * @brief Tells whether the directory entries @p first and @p second are one entry, without
 * following the symbolic links they are.
 */
bool same_entry(const fs::path& first, const fs::path& second, boost::system::error_code& error)
{
    struct stat first_status{};
    struct stat second_status{};
    if (::lstat(first.c_str(), &first_status) != 0 || ::lstat(second.c_str(), &second_status) != 0)
    {
        error.assign(errno, boost::system::system_category());
        return false;
    }
    return first_status.st_dev == second_status.st_dev
        && first_status.st_ino == second_status.st_ino;
}

} // namespace

#endif

namespace {

/**
 * @brief Returns the file the writers write into for @p path: symbolic links are followed, also
 * the ones naming a file that does not exist (which the writers would create).
 */
std::optional<fs::path> follow_symlinks(fs::path path, boost::system::error_code& error)
{
    // The limit of the links followed in one path resolution on Linux.
    constexpr int max_symlinks = 40;
    for (int symlink_count = 0; symlink_count <= max_symlinks; ++symlink_count) {
        const fs::file_status status = fs::symlink_status(path, error);
        if (status.type() == fs::file_not_found) {
            // Nothing to follow, the writers create the file. A missing directory on the way fails
            // the creation.
            error.clear();
            return path;
        }
        if (error) {
            return std::nullopt;
        }
        if (!fs::is_symlink(status)) {
            return path;
        }
        const fs::path target = fs::read_symlink(path, error);
        if (error) {
            return std::nullopt;
        }
        // A relative target is relative to the directory of the link. The path is not normalized:
        // ".." after a symbolic link to a directory leaves the directory the link names.
        path = target.is_absolute() ? target : path.parent_path() / target;
    }
    error =
        boost::system::errc::make_error_code(boost::system::errc::too_many_symbolic_link_levels);
    return std::nullopt;
}

} // namespace

OutputFileReservations::OutputFileReservations() = default;

OutputFileReservations::~OutputFileReservations() = default;

OutputFileReservations::Result OutputFileReservations::reserve(const fs::path& path)
{
    boost::system::error_code error;
    // Absolute, so that the created file is found again when the current directory changes.
    const fs::path absolute_path = fs::absolute(path, error);
    if (error) {
        return {Status::Failed, error.message()};
    }
    const std::optional<fs::path> file = follow_symlinks(absolute_path, error);
    if (!file.has_value()) {
        boost::system::error_code link_error;
        if (error == boost::system::errc::too_many_symbolic_link_levels
            || !fs::is_symlink(fs::symlink_status(absolute_path, link_error)))
        {
            return {Status::Failed, error.message()};
        }
        // A symbolic link whose target cannot be looked up, e.g. in a directory without the search
        // permission: as a link to a file that cannot be created below.
        return reserve_symlink(absolute_path);
    }

    std::unique_ptr<CreatedFile> created;
    const CreatedFile::CreateResult create_result = CreatedFile::create(*file, created, error);
    if (create_result == CreatedFile::CreateResult::Failed) {
        boost::system::error_code link_error;
        if (!fs::is_symlink(fs::symlink_status(absolute_path, link_error))) {
            return {Status::Failed, error.message()};
        }
        // A symbolic link to a file that cannot be created, e.g. in a directory removed meanwhile:
        // the writers moving their file into place replace the link itself, the others fail as
        // without the reservations. The link is the output, compared with the other links of this
        // kind.
        return reserve_symlink(absolute_path);
    }

    if (create_result == CreatedFile::CreateResult::Exists) {
        // The name exists: a file that existed before, or another name of a file reserved before,
        // e.g. a name differing in case on a file system ignoring the case of names.
        const fs::file_status status = fs::status(*file, error);
        if (error || !fs::exists(status)) {
            return {Status::Failed, "the name exists, but it does not name a file"};
        }
        if (fs::is_directory(status)) {
            return {Status::Failed, "it is a directory"};
        }
    }

    for (const Reservation& reservation : m_reservations) {
        if (reservation.symlink) {
            // The link names no existing file, it is not this file.
            continue;
        }
        error.clear();
        const bool same_file = fs::equivalent(*file, reservation.file, error);
        if (error) {
            return {Status::Failed, error.message()};
        }
        if (same_file) {
            // The file created by this reservation, if any, is removed with `created`.
            return {Status::Collision, {}};
        }
    }

    m_reservations.push_back({*file, std::move(created), false});
    return {};
}

OutputFileReservations::Result OutputFileReservations::reserve_symlink(const fs::path& path)
{
    for (const Reservation& reservation : m_reservations) {
        if (!reservation.symlink) {
            continue;
        }
        boost::system::error_code error;
        const bool same_symlink = same_entry(path, reservation.file, error);
        if (error) {
            return {Status::Failed, error.message()};
        }
        if (same_symlink) {
            return {Status::Collision, {}};
        }
    }

    m_reservations.push_back({path, nullptr, true});
    return {};
}

} // namespace Slic3r::App::CLI
