#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Biz/Utils/AtomicFile.hpp"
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

#include <algorithm>
#include <stdexcept>

namespace fs = boost::filesystem;

namespace Slic3r::Biz::PhysicalPrinter {

namespace {
inline fs::path storage_dir()
{
    return fs::path{data_dir()} / "physical_printer";
}
} // namespace

PhysicalPrinterStorage::PhysicalPrinterStorage() : PhysicalPrinterStorage(storage_dir()) {}

PhysicalPrinterStorage::PhysicalPrinterStorage(boost::filesystem::path dir) : m_dir(std::move(dir))
{
    load_all();
}

boost::filesystem::path PhysicalPrinterStorage::default_dir()
{
    return storage_dir();
}

PhysicalPrinterStorage::~PhysicalPrinterStorage() {}

void PhysicalPrinterStorage::reload()
{
    UuidPrinterMap map                             = std::move(m_map);
    std::vector<StoredPrinterLoadFailure> failures = std::move(m_load_failures);
    decltype(m_untouchable) untouchable            = std::move(m_untouchable);
    decltype(m_other_files) other_files            = std::move(m_other_files);
    m_map.clear();
    m_load_failures.clear();
    m_untouchable.clear();
    m_other_files.clear();
    LoadStatus status = LoadStatus::Failed;
    try {
        status = load_all();
    } catch (const std::exception& e) {
        // E.g. the listing of the folder fails after it was opened.
        SPDLOG_ERROR("Failed to load Physical Printer Configurations: {}", e.what());
    }
    if (status == LoadStatus::Failed || (status == LoadStatus::Missing && !map.empty())) {
        // Nothing was read: a folder that cannot be read does not mean the printers are gone.
        m_map           = std::move(map);
        m_load_failures = std::move(failures);
        m_untouchable   = std::move(untouchable);
        m_other_files   = std::move(other_files);
        throw std::runtime_error("The physical printers cannot be read.");
    }
}

PhysicalPrinterStorage::LoadStatus PhysicalPrinterStorage::load_all()
{
    const fs::path dir_path = m_dir;
    boost::system::error_code ec;
    fs::directory_iterator it(dir_path, ec);

    if (ec == boost::system::errc::no_such_file_or_directory) {
        SPDLOG_INFO("No Physical Printer Configurations stored yet.");
        return LoadStatus::Missing;
    }
    if (ec) {
        SPDLOG_ERROR("Failed to load Physical Printer Configurations: {}", ec.message());
        return LoadStatus::Failed;
    }

    // Loaded file name -> uuid of its printer, and the files which were not loaded.
    std::map<std::string, std::string> loaded_files;
    std::set<std::string> kept_files;
    for (const auto& entry : it) {
        const std::string file_name = entry.path().filename().string();
        if (Utils::is_temporary_file_name(file_name)) {
            // Left by a save which was interrupted, see save_one(). The printer file is intact.
            continue;
        }
        const fs::file_status status = fs::status(entry.path(), ec);
        if (ec == boost::system::errc::no_such_file_or_directory) {
            // A link whose target is gone (e.g. on a drive which is not mounted): skipped, as the
            // other entries which are not printer files.
            ec.clear();
            kept_files.insert(file_name);
            continue;
        }
        const bool regular_file = fs::is_regular_file(status);
        if (ec) {
            // E.g. a folder without search permission: its entries are listed, but none can be
            // read. Nothing is loaded, and no file is touched.
            SPDLOG_ERROR(
                "Failed to load Physical Printer Configurations: {}: {}",
                file_name,
                ec.message()
            );
            m_map.clear();
            m_load_failures.clear();
            return LoadStatus::Failed;
        }
        if (!regular_file) {
            kept_files.insert(file_name);
            continue;
        }
        const auto fail = [&](std::string reason)
        {
            SPDLOG_ERROR(
                "Physical printer {} was not loaded, the file is kept: {}",
                entry.path().string(),
                reason
            );
            kept_files.insert(file_name);
            m_load_failures.push_back({file_name, std::move(reason)});
        };

        boost::nowide::ifstream file(entry.path().string());
        if (!file.is_open()) {
            fail("The file cannot be opened.");
            continue;
        }

        nlohmann::ordered_json json;
        // A fixed message with the place of the error: the message of the parser can quote the
        // file, which may hold a password or an API key.
        try {
            file >> json;
        } catch (const nlohmann::json::parse_error& e) {
            fail(fmt::format("The file is not a valid JSON (error at byte {}).", e.byte));
            continue;
        } catch (const std::exception&) {
            fail("The file is not a valid JSON.");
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

    consolidate_files(loaded_files, kept_files);
    return LoadStatus::Loaded;
}

void PhysicalPrinterStorage::consolidate_files(
    const std::map<std::string, std::string>& loaded_files,
    const std::set<std::string>& kept_files
)
{
    const fs::path dir_path = m_dir;
    boost::system::error_code ec;
    fs::directory_iterator it(dir_path, ec);

    if (ec) {
        SPDLOG_ERROR("Failed to consolidate Physical Printer Configurations: {}", ec.message());
        return;
    }

    // The file of each printer must be free of files which were not loaded before anything is
    // deleted or written.
    for (const auto& [uuid, printer] : m_map) {
        move_aside_from_file_of(uuid, loaded_files, kept_files);
    }

    // Loaded files which are not named by the uuid of their printer, and that uuid.
    std::vector<std::pair<fs::path, std::string>> misnamed;
    for (const auto& entry : it) {
        // A file which was not loaded is never touched.
        const auto loaded = loaded_files.find(entry.path().filename().string());
        if (loaded == loaded_files.end() || m_untouchable.contains(loaded->second)) {
            continue;
        }
        std::string current_stem = entry.path().stem().string();
        if (m_map.find(current_stem) == m_map.end()) {
            misnamed.emplace_back(entry.path(), loaded->second);
        }
    }
    if (misnamed.empty()) {
        return;
    }
    std::set<std::string> saved;
    for (const auto& [uuid, printer] : m_map) {
        const tl::expected<void, std::string> written = save_one(printer);
        if (written) {
            saved.insert(uuid);
        } else {
            SPDLOG_ERROR("Physical printer {} is not saved: {}", uuid, written.error());
        }
    }
    for (const auto& [path, uuid] : misnamed) {
        // Deleted only once the printer is in the file of its uuid, so that it is not lost.
        if (!saved.contains(uuid)) {
            SPDLOG_ERROR(
                "Physical printer file {} is kept, its printer is not saved.",
                path.string()
            );
        } else if (fs::remove(path, ec); ec) {
            SPDLOG_ERROR(
                "Physical printer file {} is kept, it cannot be deleted: {}",
                path.string(),
                ec.message()
            );
        } else {
            continue;
        }
        // Loaded again at the next start: deleted before the printer is changed or removed.
        m_other_files[uuid].insert(path.filename().string());
    }
}

void PhysicalPrinterStorage::move_aside_from_file_of(
    const std::string& uuid,
    const std::map<std::string, std::string>& loaded_files,
    const std::set<std::string>& kept_files
)
{
    const fs::path dir_path  = m_dir;
    const fs::path file_path = dir_path / (uuid + ".json");
    boost::system::error_code ec;
    if (!fs::exists(fs::symlink_status(file_path, ec))) {
        return;
    }
    // By the file system: on a case-insensitive volume "<uuid>.JSON" is the file of the uuid too.
    const auto is_file_of_uuid = [&](const std::string& name)
    {
        boost::system::error_code equivalent_ec;
        return name == file_path.filename().string()
            || fs::equivalent(dir_path / name, file_path, equivalent_ec);
    };
    for (const auto& [name, loaded_uuid] : loaded_files) {
        if (is_file_of_uuid(name)) {
            return;
        }
    }

    // A file which was not loaded is there. It would be written or deleted in place of the
    // printer, so it is moved, unchanged, to a directory which is never loaded.
    bool moved{false};
    for (const std::string& name : kept_files) {
        if (!is_file_of_uuid(name)) {
            continue;
        }
        const fs::path rejected_dir{dir_path / "rejected"};
        const fs::path original{name};
        fs::path target{rejected_dir / name};
        for (int i = 2; fs::exists(fs::symlink_status(target, ec)); ++i) {
            const std::string stem{original.stem().string()};
            target = rejected_dir / fmt::format("{}-{}{}", stem, i, original.extension().string());
        }
        ec.clear();
        fs::create_directories(rejected_dir, ec);
        if (!ec) {
            fs::rename(dir_path / name, target, ec);
        }
        if (ec) {
            SPDLOG_ERROR(
                "Physical printer file {} cannot be moved to {}: {}",
                name,
                target.string(),
                ec.message()
            );
            break;
        }
        moved = true;
        const std::string moved_to{"rejected/" + target.filename().string()};
        const std::string note{fmt::format(
            "It was moved unchanged to {}, because a loaded copy of its printer is stored as {}.",
            moved_to,
            file_path.filename().string()
        )};
        const auto failure{
            std::ranges::find(m_load_failures, name, &StoredPrinterLoadFailure::file_name)
        };
        if (failure != m_load_failures.end()) {
            failure->reason += " " + note;
        } else {
            m_load_failures.push_back({name, note});
        }
    }

    ec.clear();
    if (!moved || fs::exists(fs::symlink_status(file_path, ec))) {
        // Nothing of the printer is deleted or written then, the file there is kept as it is.
        m_untouchable.insert(uuid);
        m_load_failures.push_back(
            {file_path.filename().string(),
             fmt::format(
                 "It could not be moved aside, so the printer {} is not stored there and its other "
                 "files are kept.",
                 uuid
             )}
        );
    }
}

tl::expected<void, std::string>
PhysicalPrinterStorage::save_one(const PhysicalPrinterConfig& printer) const
{
    const fs::path dir_path  = m_dir;
    const fs::path full_path = dir_path / (printer.uuid + ".json");
    if (m_untouchable.contains(printer.uuid)) {
        // The file of the uuid is one which could not be loaded nor moved aside.
        return tl::unexpected(
            fmt::format(
                "The file {} could not be loaded and is kept unchanged, so the printer cannot be "
                "stored there.",
                full_path.string()
            )
        );
    }

    boost::system::error_code ec;
    fs::create_directories(dir_path, ec);
    if (ec) {
        return tl::unexpected(
            fmt::format("The folder {} cannot be created: {}", dir_path.string(), ec.message())
        );
    }

    // Thrown by the writer below, with the reason for the user.
    struct WriteFailure : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };
    // Replaced atomically, so that a failed or interrupted save keeps the previous file, with
    // the permissions and the access control list of the file, which holds credentials. A file
    // which a rename cannot keep (see write_file_atomically_with()) is written in place as before.
    // Secret: the credentials are never written into a file others could open from its creation,
    // and a file in a folder which allows no new files is written in place as before.
    try {
        const std::string content   = printer_to_json(printer).dump(2);
        const std::error_code error = Utils::write_file_atomically_with(
            full_path,
            [&content, &full_path](const fs::path& path)
            {
                boost::nowide::ofstream out(path.string(), std::ios::binary);
                if (!out.is_open()) {
                    throw WriteFailure(
                        fmt::format("The file {} cannot be opened for writing.", full_path.string())
                    );
                }
                out << content;
                out.close();
                if (out.fail()) {
                    throw WriteFailure(
                        fmt::format("The file {} cannot be written.", full_path.string())
                    );
                }
            },
            Utils::ContentSecrecy::Secret
        );
        if (error) {
            const std::string reason = error.message();
            return tl::unexpected(
                fmt::format("The file {} cannot be written: {}", full_path.string(), reason)
            );
        }
    } catch (const WriteFailure& e) {
        return tl::unexpected(std::string{e.what()});
    } catch (const nlohmann::json::exception&) {
        // A fixed message, as when a file is loaded: the message of the library can quote the
        // printer, e.g. a byte of a password which is not valid UTF-8.
        return tl::unexpected(
            fmt::format(
                "The printer cannot be converted to JSON, so the file {} is not written.",
                full_path.string()
            )
        );
    } catch (const std::exception& e) {
        return tl::unexpected(
            fmt::format("The file {} cannot be written: {}", full_path.string(), e.what())
        );
    }
    return {};
}

tl::expected<void, std::string>
PhysicalPrinterStorage::delete_other_files_of(const std::string& uuid)
{
    const auto other_files = m_other_files.find(uuid);
    if (other_files == m_other_files.end()) {
        return {};
    }
    std::set<std::string>& names = other_files->second;
    for (auto name = names.begin(); name != names.end();) {
        const fs::path path = m_dir / *name;
        boost::system::error_code ec;
        fs::remove(path, ec);
        if (ec) {
            return tl::unexpected(
                fmt::format(
                    "The file {}, which the printer was also loaded from, cannot be deleted: {}",
                    path.string(),
                    ec.message()
                )
            );
        }
        name = names.erase(name);
    }
    m_other_files.erase(other_files);
    return {};
}

tl::expected<void, std::string> PhysicalPrinterStorage::remove_one(const std::string& uuid)
{
    auto it = m_map.find(uuid);
    if (it == m_map.end()) {
        SPDLOG_ERROR("Attempted to remove non-existent physical printer uuid: {}", uuid);
        return {};
    }

    const fs::path file_path = m_dir / (uuid + ".json");
    if (m_untouchable.contains(uuid)) {
        // The printer was loaded from a file of another name, which is kept, as is the file of its
        // uuid, so that it is loaded again at the next start.
        return tl::unexpected(
            fmt::format(
                "The file {} could not be loaded and is kept unchanged, so the printer, which was "
                "loaded from a file of another name, is kept too.",
                file_path.string()
            )
        );
    }
    // The other files first: when one cannot be deleted, the printer is kept, and so is the file
    // of its uuid.
    if (const tl::expected<void, std::string> deleted = delete_other_files_of(uuid); !deleted) {
        return deleted;
    }
    boost::system::error_code ec;
    fs::remove(file_path, ec);
    if (ec) {
        return tl::unexpected(
            fmt::format("The file {} cannot be deleted: {}", file_path.string(), ec.message())
        );
    }
    m_map.erase(it);
    return {};
}

const UuidPrinterMap& PhysicalPrinterStorage::all_printers() const
{
    return m_map;
}

const std::vector<StoredPrinterLoadFailure>& PhysicalPrinterStorage::load_failures() const
{
    return m_load_failures;
}

tl::expected<std::string, std::string> PhysicalPrinterStorage::
    save_or_create(const PhysicalPrinterConfig& printer, OnSaveFailure on_failure)
{
    PhysicalPrinterConfig stored = printer;
    if (stored.uuid.empty()) {
        stored.uuid = boost::uuids::to_string(boost::uuids::random_generator()());
    }

    // Held in memory only once it is written, so that the printers held in memory are as their
    // files (see OnSaveFailure about a file cut part way). The files of other names the printer
    // was loaded from would bring the previous printer back at the next start, so they are deleted
    // before.
    tl::expected<void, std::string> written{};
    if (const auto previous = m_map.find(stored.uuid);
        previous != m_map.end() && m_other_files.contains(stored.uuid))
    {
        // The file of the uuid may not hold the printer yet (it could not be written at the
        // start), so the printer is written there before, and is not lost when a step fails.
        written = save_one(previous->second);
        if (written) {
            written = delete_other_files_of(stored.uuid);
        }
    }
    if (written) {
        written = save_one(stored);
    }
    if (!written) {
        SPDLOG_ERROR("Physical printer {} is not saved: {}", stored.uuid, written.error());
        if (on_failure == OnSaveFailure::KeepGiven) {
            m_map[stored.uuid] = std::move(stored);
        }
        return tl::unexpected(written.error());
    }
    const std::string uuid = stored.uuid;
    m_map[uuid]            = std::move(stored);
    return uuid;
}

} // namespace Slic3r::Biz::PhysicalPrinter
