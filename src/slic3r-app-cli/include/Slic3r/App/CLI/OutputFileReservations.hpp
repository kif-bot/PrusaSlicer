#pragma once

#include <string>
#include <vector>

#include <boost/filesystem/path.hpp>

namespace Slic3r::App::CLI {

/**
 * @brief Output files reserved before any of them is written, so that no two outputs are written
 * into one file.
 *
 * Whether two paths name one file is decided by the file system: by symbolic and hard links, "..",
 * and on some file systems by the case or the Unicode normalization of the names (e.g. NTFS and
 * APFS ignore the case of names by default, APFS also their normalization). Instead of guessing
 * these rules, every output file is made to exist: an existing file is kept as it is, a missing one
 * is created empty, failing when the name exists already. The files are then compared by their
 * identity.
 *
 * The files created by the reservation are removed again unless they were written (keep()), so a
 * failure leaves nothing behind. Files that existed before are never removed.
 */
class OutputFileReservations final
{
public:
    enum class Status
    {
        Reserved,
        /** The file is the file of an earlier reservation. */
        Collision,
        /** The file cannot be created or cannot be written into. */
        Failed
    };

    struct Result
    {
        Status status{Status::Reserved};
        /** The reason of a failure. */
        std::string error;
    };

    OutputFileReservations() = default;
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

    /**
     * @brief The file at @p path was written, it is not removed any more.
     */
    void keep(const boost::filesystem::path& path);

    /**
     * @brief Ends the reservation of the file at @p path, the file is removed when the reservation
     * created it.
     */
    void release(const boost::filesystem::path& path);

private:
    struct Reservation
    {
        boost::filesystem::path path;
        /** The file was created by the reservation and was not written since. */
        bool created{false};
    };

    std::vector<Reservation> m_reservations;
};

} // namespace Slic3r::App::CLI
