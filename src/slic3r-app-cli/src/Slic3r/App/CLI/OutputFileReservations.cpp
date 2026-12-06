#include "Slic3r/App/CLI/OutputFileReservations.hpp"

#include "Slic3r/Log.hpp"

#include <algorithm>

#include <boost/filesystem/operations.hpp>
#include <boost/system/error_code.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fs = boost::filesystem;

namespace Slic3r::App::CLI {

namespace {

enum class CreateResult
{
    Created,
    Exists,
    Failed
};

/**
 * @brief Creates an empty file at @p path, unless the file system has an entry of that name
 * already (O_CREAT | O_EXCL).
 */
CreateResult create_new_file(const fs::path& path, boost::system::error_code& error)
{
#ifdef _WIN32
    const HANDLE handle = ::CreateFileW(
        path.c_str(),
        GENERIC_WRITE,
        0,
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
    ::CloseHandle(handle);
    return CreateResult::Created;
#else
    int file_descriptor = -1;
    do {
        file_descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    } while (file_descriptor < 0 && errno == EINTR);
    if (file_descriptor < 0) {
        if (errno == EEXIST) {
            return CreateResult::Exists;
        }
        error.assign(errno, boost::system::system_category());
        return CreateResult::Failed;
    }
    ::close(file_descriptor);
    return CreateResult::Created;
#endif
}

void remove_created_file(const fs::path& path)
{
    boost::system::error_code error;
    fs::remove(path, error);
    if (error) {
        SPDLOG_WARN("Cannot remove the output file {}: {}", path.string(), error.message());
    }
}

} // namespace

OutputFileReservations::~OutputFileReservations()
{
    for (const Reservation& reservation : m_reservations) {
        if (reservation.created) {
            remove_created_file(reservation.path);
        }
    }
}

OutputFileReservations::Result OutputFileReservations::reserve(const fs::path& path)
{
    boost::system::error_code error;
    const CreateResult create_result = create_new_file(path, error);
    if (create_result == CreateResult::Failed) {
        return {Status::Failed, error.message()};
    }
    const bool created = create_result == CreateResult::Created;

    if (!created) {
        // The name exists: a file that existed before, or another name of a file reserved before,
        // e.g. a name differing in case on a file system ignoring the case of names.
        const fs::file_status status = fs::status(path, error);
        if (error || !fs::exists(status)) {
            return {Status::Failed, "the name exists, but it does not name a file"};
        }
        if (fs::is_directory(status)) {
            return {Status::Failed, "it is a directory"};
        }
    }

    for (const Reservation& reservation : m_reservations) {
        error.clear();
        const bool same_file = fs::equivalent(path, reservation.path, error);
        if (error || same_file) {
            if (created) {
                remove_created_file(path);
            }
            return error ? Result{Status::Failed, error.message()} : Result{Status::Collision, {}};
        }
    }

    m_reservations.push_back({path, created});
    return {};
}

void OutputFileReservations::keep(const fs::path& path)
{
    for (Reservation& reservation : m_reservations) {
        if (reservation.path == path) {
            reservation.created = false;
        }
    }
}

void OutputFileReservations::release(const fs::path& path)
{
    const auto released = std::ranges::stable_partition(
        m_reservations,
        [&path](const Reservation& reservation) { return reservation.path != path; }
    );
    for (const Reservation& reservation : released) {
        if (reservation.created) {
            remove_created_file(reservation.path);
        }
    }
    m_reservations.erase(released.begin(), released.end());
}

} // namespace Slic3r::App::CLI
