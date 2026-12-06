#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Log.hpp"

#include <nlohmann/json.hpp>
#include <boost/filesystem.hpp>
#include <boost/system/error_code.hpp>
#include <boost/nowide/fstream.hpp>

#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <fmt/format.h>

namespace fs = boost::filesystem;

namespace Slic3r::Biz::PhysicalPrinter {

namespace {
inline fs::path storage_dir()
{
    static const fs::path dir = fs::path{data_dir()} / "physical_printer";
    return dir;
}
} // namespace

PhysicalPrinterStorage::PhysicalPrinterStorage()
{
    load_all();
}

PhysicalPrinterStorage::~PhysicalPrinterStorage() {}

void PhysicalPrinterStorage::load_all()
{
    const fs::path dir_path = storage_dir();
    boost::system::error_code ec;
    fs::directory_iterator it(dir_path, ec);

    if (ec == boost::system::errc::no_such_file_or_directory) {
        SPDLOG_INFO("No Physical Printer Configurations stored yet.");
        return;
    }
    if (ec) {
        SPDLOG_ERROR("Failed to load Physical Printer Configurations: {}", ec.message());
        return;
    }

    // Loaded file name -> uuid of its printer.
    std::map<std::string, std::string> loaded_files;
    for (const auto& entry : it) {
        if (!fs::is_regular_file(entry.path(), ec)) {
            continue;
        }
        const std::string file_name = entry.path().filename().string();
        const auto fail             = [&](std::string reason)
        {
            SPDLOG_ERROR(
                "Physical printer {} was not loaded, the file is kept: {}",
                entry.path().string(),
                reason
            );
            m_load_failures.push_back({file_name, std::move(reason)});
        };

        boost::nowide::ifstream file(entry.path().string());
        if (!file.is_open()) {
            fail("The file cannot be opened.");
            continue;
        }

        nlohmann::ordered_json json;
        try {
            file >> json;
        } catch (const std::exception& e) {
            fail(fmt::format("The file is not a valid JSON: {}", e.what()));
            continue;
        }

        auto printer = printer_from_json(json);
        if (!printer) {
            fail(printer.error());
            continue;
        }
        if (printer->uuid.empty()) {
            fail("The printer has no uuid.");
            continue;
        }

        const std::string uuid = printer->uuid;
        loaded_files[file_name] = uuid;
        m_map[uuid]             = std::move(printer.value());
    }

    consolidate_files(loaded_files);
}

void
PhysicalPrinterStorage::consolidate_files(const std::map<std::string, std::string>& loaded_files)
{
    const fs::path dir_path = storage_dir();
    for (const auto& [file_name, uuid] : loaded_files) {
        const std::string target_name = uuid + ".json";
        if (file_name == target_name) {
            continue;
        }
        // The file is moved as it is, so a failure leaves it in place and nothing is written.
        // An existing file of that name (a copy, or a file which could not be loaded) is kept.
        const fs::path target = dir_path / target_name;
        boost::system::error_code ec;
        const fs::file_status target_status = fs::symlink_status(target, ec);
        if (target_status.type() != fs::file_not_found) {
            SPDLOG_WARN(
                "Physical printer file {} is kept, the file {} exists already.",
                file_name,
                target_name
            );
            continue;
        }
        fs::rename(dir_path / file_name, target, ec);
        if (ec) {
            SPDLOG_ERROR(
                "Physical printer file {} is kept, it cannot be renamed to {}: {}",
                file_name,
                target_name,
                ec.message()
            );
        }
    }
}

void PhysicalPrinterStorage::save_one(const std::string& uuid)
{
    auto it = m_map.find(uuid);
    if (it == m_map.end()) {
        SPDLOG_ERROR("Attempted to save non-existent physical printer uuid: {}", uuid);
        return;
    }

    const fs::path dir_path = storage_dir();
    boost::system::error_code ec;
    fs::create_directories(dir_path, ec);
    if (ec) {
        SPDLOG_ERROR("Failed to create directory for Physical Printers: {}", ec.message());
        return;
    }

    fs::path full_path = dir_path / (uuid + ".json");
    boost::nowide::ofstream out(full_path.string());

    if (!out.is_open()) {
        SPDLOG_ERROR("Failed to open file for writing: {}", full_path.string());
        return;
    }
    try {
        nlohmann::ordered_json json = printer_to_json(it->second);
        out << json.dump(2);
    } catch (...) {
        SPDLOG_ERROR("Failed to write physical printer in json file: {}", full_path.string());
    }
}

void PhysicalPrinterStorage::remove_one(const std::string& uuid)
{
    auto it = m_map.find(uuid);
    if (it == m_map.end()) {
        SPDLOG_ERROR("Attempted to remove non-existent physical printer uuid: {}", uuid);
        return;
    }

    m_map.erase(it);

    const fs::path file_path = storage_dir() / (uuid + ".json");
    boost::system::error_code ec;

    fs::remove(file_path, ec);
    if (ec) {
        SPDLOG_ERROR(
            "Failed to delete physical printer file {}: {}",
            file_path.string(),
            ec.message()
        );
    }
}

const UuidPrinterMap& PhysicalPrinterStorage::all_printers() const
{
    return m_map;
}

const std::vector<StoredPrinterLoadFailure>& PhysicalPrinterStorage::load_failures() const
{
    return m_load_failures;
}

const Biz::PhysicalPrinter::PhysicalPrinterConfig& PhysicalPrinterStorage::save_or_create(
    const PhysicalPrinterConfig& printer
)
{
    const std::string uuid = printer.uuid.empty() ?
        boost::uuids::to_string(boost::uuids::random_generator()()) :
        printer.uuid;

    m_map[uuid]      = printer;
    m_map[uuid].uuid = uuid;

    save_one(uuid);
    return m_map.at(uuid);
}

} // namespace Slic3r::Biz::PhysicalPrinter
