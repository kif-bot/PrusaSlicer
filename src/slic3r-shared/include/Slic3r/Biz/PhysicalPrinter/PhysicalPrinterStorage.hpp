#pragma once

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include <boost/filesystem/path.hpp>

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

    void remove_one(const std::string& uuid);

    const UuidPrinterMap& all_printers() const;

    /// Stored files which could not be loaded, so that the user can be told about them.
    const std::vector<StoredPrinterLoadFailure>& load_failures() const;

    const Biz::PhysicalPrinter::PhysicalPrinterConfig& save_or_create(
        const Biz::PhysicalPrinter::PhysicalPrinterConfig& printer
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
    void save_one(const std::string& uuid);
    void save_all();
    /**
     * Deletes loaded files whose name is not the uuid of a printer held in memory, then saves the
     * printers. Files which were not loaded (kept_files) are never deleted or written.
     */
    void consolidate_files(
        const std::map<std::string, std::string>& loaded_files,
        const std::set<std::string>& kept_files
    );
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
};

} // namespace Slic3r::Biz::PhysicalPrinter
