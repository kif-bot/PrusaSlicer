#pragma once

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Slic3r::Biz::PhysicalPrinter {

using UuidPrinterMap = std::map<std::string, PhysicalPrinterConfig>;

/// A stored physical printer file which could not be loaded. The file is kept untouched.
struct StoredPrinterLoadFailure
{
    std::string file_name;
    std::string reason;
};

/// Persists host-upload physical printers as one JSON file per uuid under {data_dir}/physical_printer.
class PhysicalPrinterStorage
{
public:
    /// The printers of default_dir().
    PhysicalPrinterStorage();
    /// The printers of @p dir instead (an import into another data directory, tests).
    explicit PhysicalPrinterStorage(boost::filesystem::path dir);
    ~PhysicalPrinterStorage();

    /// {data_dir}/physical_printer, of the data directory when it was first asked for.
    static boost::filesystem::path default_dir();

    /**
     * @brief Loads the printers of the folder again, e.g. after files were added by an import.
     * Throws std::runtime_error when the folder cannot be read, or is gone while printers were
     * loaded; the printers loaded before stay then.
     */
    void reload();

    /**
     * @brief Removes the printer and deletes its files: the file of its uuid, and the files of
     * other names it was loaded from which are kept (see consolidate_files()).
     * @return The reason, for the user, when a file cannot be deleted. The printer is kept then,
     * as the next start loads it again from the file which is left.
     */
    tl::expected<void, std::string> remove_one(const std::string& uuid);

    const UuidPrinterMap& all_printers() const;

    /// Stored files which could not be loaded, so that the user can be told about them.
    const std::vector<StoredPrinterLoadFailure>& load_failures() const;

    /// What save_or_create() holds in memory when the file of the printer cannot be written.
    enum class OnSaveFailure
    {
        /// The printer as it was before (none for a new printer), as its file was before the save.
        /// A file written in place which the write cut part way is not loaded at the next start
        /// (#566).
        KeepPrevious,
        /// The given printer, for a change which is made again at every start (a migration).
        KeepGiven,
    };

    /**
     * @brief Stores @p printer, under a new uuid when it has none, and writes its file. The files
     * of other names the printer was loaded from which are kept (see consolidate_files()) are
     * deleted first, once the file of the uuid holds the printer as it was, so that they
     * cannot bring the previous settings back at the next start.
     * @return The uuid of the stored printer, or the reason, for the user, why its files could not
     * be written or deleted; what is held in memory then follows @p on_failure.
     */
    tl::expected<std::string, std::string> save_or_create(
        const Biz::PhysicalPrinter::PhysicalPrinterConfig& printer,
        OnSaveFailure on_failure = OnSaveFailure::KeepPrevious
    );

private:
    /// Whether the folder could be listed (Missing: it does not exist).
    enum class LoadStatus
    {
        Loaded,
        Missing,
        Failed,
    };
    LoadStatus load_all();
    /// Writes the file of @p printer. @return The reason, for the user, when it cannot be written.
    tl::expected<void, std::string> save_one(const PhysicalPrinterConfig& printer) const;
    /**
     * When a loaded file is not named by the uuid of its printer, saves the printers, and deletes
     * such a file once the file of its printer is written. Such a file which is kept, because the
     * file of its printer cannot be written or it cannot be deleted, is remembered in
     * m_other_files. Files which were not loaded (kept_files) are never deleted or written.
     */
    void consolidate_files(
        const std::map<std::string, std::string>& loaded_files,
        const std::set<std::string>& kept_files
    );
    /**
     * Deletes the files of other names the printer @p uuid was loaded from (m_other_files).
     * @return The reason, for the user, when one cannot be deleted; the files which are not
     * deleted stay in m_other_files then.
     */
    tl::expected<void, std::string> delete_other_files_of(const std::string& uuid);
    /**
     * Moves a file which was not loaded from the file of the printer @p uuid to the subdirectory
     * "rejected", which is never loaded, and reports it. When it cannot be moved, no file of the
     * printer is deleted or written.
     */
    void move_aside_from_file_of(
        const std::string& uuid,
        const std::map<std::string, std::string>& loaded_files,
        const std::set<std::string>& kept_files
    );

private:
    boost::filesystem::path m_dir;
    UuidPrinterMap m_map;
    std::vector<StoredPrinterLoadFailure> m_load_failures;
    /// Printers whose file is taken by a file which could not be moved aside.
    std::set<std::string> m_untouchable;
    /**
     * Loaded files not named by the uuid of their printer which are kept, by the uuid of the
     * printer. Each is loaded again at the next start, so it is deleted before the printer is
     * changed or removed.
     */
    std::map<std::string, std::set<std::string>> m_other_files;
};

} // namespace Slic3r::Biz::PhysicalPrinter
