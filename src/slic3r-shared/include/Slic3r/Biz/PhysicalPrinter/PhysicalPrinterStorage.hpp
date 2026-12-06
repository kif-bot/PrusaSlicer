#pragma once

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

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
    PhysicalPrinterStorage();
    ~PhysicalPrinterStorage();

    void remove_one(const std::string& uuid);

    const UuidPrinterMap& all_printers() const;

    /// Stored files which could not be loaded, so that the user can be told about them.
    const std::vector<StoredPrinterLoadFailure>& load_failures() const;

    const Biz::PhysicalPrinter::PhysicalPrinterConfig& save_or_create(
        const Biz::PhysicalPrinter::PhysicalPrinterConfig& printer
    );

private:
    void load_all();
    void save_one(const std::string& uuid);
    /// Saves every printer except those whose file is one of kept_files.
    void save_all(const std::set<std::string>& kept_files);
    /**
     * Deletes loaded files whose name is not the uuid of a printer held in memory, then saves the
     * printers. Files which were not loaded (kept_files) are never deleted or written, and a copy
     * whose printer would be written to such a file is kept.
     */
    void consolidate_files(
        const std::map<std::string, std::string>& loaded_files,
        const std::set<std::string>& kept_files
    );

private:
    UuidPrinterMap m_map;
    std::vector<StoredPrinterLoadFailure> m_load_failures;
};

} // namespace Slic3r::Biz::PhysicalPrinter
