#pragma once

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp"

#include <map>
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
    /**
     * Renames each loaded file to the name given by the uuid of its printer, unless a file or
     * anything else of that name exists already. A file which cannot be renamed is kept as it is,
     * files which could not be loaded are never touched.
     */
    void consolidate_files(const std::map<std::string, std::string>& loaded_files);

private:
    UuidPrinterMap m_map;
    std::vector<StoredPrinterLoadFailure> m_load_failures;
};

} // namespace Slic3r::Biz::PhysicalPrinter
