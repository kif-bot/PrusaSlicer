#pragma once

#include <memory>
#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>

namespace Slic3r::App::CLI {

/**
 * @brief Output files reserved while they are compared, before any of them is written, so that no
 * two outputs are written into one file.
 *
 * Whether two paths name one file is decided by the file system: by symbolic and hard links, "..",
 * and on some file systems by the case or the Unicode normalization of the names (e.g. NTFS and
 * APFS ignore the case of names by default, APFS also their normalization). Instead of guessing
 * these rules, every output file is made to exist: symbolic links are followed to the file they
 * name, also when that file does not exist, an existing file is kept as it is, a missing one is
 * created empty, failing when the name exists already. The files are then compared by their
 * identity. A symbolic link naming a file that cannot be looked up or created, e.g. in a directory
 * removed meanwhile or without the search permission, is the output itself: the writers moving
 * their file into place replace the link. Such links are compared with each other only.
 *
 * The reservations last only while the files are compared: the files created by them are removed
 * when the reservations are destroyed, which has to happen before any output is written. The
 * writers then create their files exactly as without the reservations (permissions, ownership,
 * their own temporary file and rename). Files that existed before are never removed.
 *
 * The created files are not kept open, only their identity is kept, so any number of outputs can
 * be reserved. A created file is removed only while its name still names the empty file the
 * reservation created: a file that another process wrote into the name, or moved onto it, is left
 * alone. On Windows, the name is compared and removed through one handle, so no other file can be
 * removed. Elsewhere, another process replacing the file between the comparison and the removal is
 * not detected.
 */
class OutputFileReservations final
{
public:
    enum class Status
    {
        Reserved,
        /** The file is the file of an earlier reservation. */
        Collision,
        /** The file cannot be created, or the path does not name a file. */
        Failed
    };

    struct Result
    {
        Status status{Status::Reserved};
        /** The reason of a failure. */
        std::string error;
    };

    OutputFileReservations();
    ~OutputFileReservations();

    OutputFileReservations(const OutputFileReservations&)            = delete;
    OutputFileReservations& operator=(const OutputFileReservations&) = delete;
    OutputFileReservations(OutputFileReservations&&)                 = delete;
    OutputFileReservations& operator=(OutputFileReservations&&)      = delete;

    /**
     * @brief Reserves the file at @p path: creates it when it does not exist, and compares it with
     * the files reserved so far. Nothing is reserved unless the status is Status::Reserved.
     */
    Result reserve(const boost::filesystem::path& path);

private:
    class CreatedFile;

    struct Reservation
    {
        /**
         * The file named by the reserved path, symbolic links followed, or the symbolic link itself
         * if `symlink`.
         */
        boost::filesystem::path file;
        /** The file was created by the reservation. */
        std::unique_ptr<CreatedFile> created;
        /**
         * The reserved path is a symbolic link naming a file that cannot be looked up or created.
         */
        bool symlink{false};
    };

    /** Reserves the symbolic link at the absolute @p path itself. */
    Result reserve_symlink(const boost::filesystem::path& path);

    std::vector<Reservation> m_reservations;
};

} // namespace Slic3r::App::CLI
