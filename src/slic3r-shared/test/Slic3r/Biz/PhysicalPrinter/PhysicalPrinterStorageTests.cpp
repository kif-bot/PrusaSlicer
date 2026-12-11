#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/ScopedFileSizeLimit.hpp"
#include "Slic3r/TestUtils/TestData.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <cerrno>
#include <cstdint>
#include <iterator>
#include <optional>
#include <set>
#include <string>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/xattr.h>
#endif

namespace fs = boost::filesystem;
using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterConfig;
using Slic3r::Biz::PhysicalPrinter::PhysicalPrinterStorage;

namespace {

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    REQUIRE(file.is_open());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    REQUIRE(file.is_open());
    file << content;
}

nlohmann::ordered_json stored_printer(const std::string& uuid, const std::string& host)
{
    PhysicalPrinterConfig printer;
    Slic3r::Biz::PhysicalPrinter::PrinterUpload upload;
    upload.type     = Slic3r::Domain::PrusaLink;
    upload.api_key  = "key";
    printer.payload = upload;
    printer.host    = host;
    printer.name    = "Stored printer";
    printer.uuid    = uuid;
    Slic3r::Domain::Preset::HwToolConfig tool{
        .id       = "tool",
        .features = {{"nozzle_diameter", Slic3r::Domain::Preset::FeatureValue{0.4}}},
    };
    printer.hw_config = Slic3r::Domain::Preset::HwPrinterConfig{
        .id         = "config",
        .printer_id = "printer",
        .vendor_id  = "vendor",
        .name       = "Printer",
        .technology = Slic3r::Domain::PrinterTechnology::FFF,
        .model      = {"model", "base_model"},
        .tool_count = 1,
        .tools      = {tool},
    };
    return Slic3r::Biz::PhysicalPrinter::printer_to_json(printer);
}

/// What a printer held in memory is written as.
std::string written(const PhysicalPrinterStorage& storage, const std::string& uuid)
{
    return Slic3r::Biz::PhysicalPrinter::printer_to_json(storage.all_printers().at(uuid)).dump(2);
}

/**
 * Stored printer files in the physical printer directory of the test data directory. The files
 * are removed at the end.
 */
struct StorageFixture
{
    StorageFixture()
    {
        fs::create_directories(dir);
    }

    ~StorageFixture()
    {
        boost::system::error_code ec;
        for (const std::string& name : names) {
            fs::remove(dir / name, ec);
        }
    }

    fs::path file(const std::string& name)
    {
        names.insert(name);
        return dir / name;
    }

    static fs::path storage_dir()
    {
        Slic3r::set_data_dir(Tests::get_datadir().string());
        return fs::path{Slic3r::data_dir()} / "physical_printer";
    }

    const fs::path dir{storage_dir()};
    std::set<std::string> names;
};

const std::string UUID{"5c7d1e2f-storage-test-printer"};

} // namespace

// The outcome of the consolidation of files which load is that of the release this test was
// written for, the test passes there too.
TEST_CASE_METHOD(
    StorageFixture,
    "A differently named copy of a stored printer is replaced by the file of its uuid",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{file(UUID + ".json")};
    const fs::path copy{file("printer-backup.json")};
    // Another printer, written in a different layout: the consolidation rewrites it.
    const std::string other_uuid{"5c7d1e2f-storage-test-other"};
    const fs::path other{file(other_uuid + ".json")};
    write_file(other, stored_printer(other_uuid, "other.local").dump(4));

    SECTION("nothing of the name of the uuid")
    {
        write_file(copy, stored_printer(UUID, "copy.local").dump(4));
        {
            const PhysicalPrinterStorage storage;
            REQUIRE(storage.all_printers().contains(UUID));
            CHECK(storage.all_printers().at(UUID).host == "copy.local");
            CHECK_FALSE(fs::exists(copy));
            REQUIRE(fs::is_regular_file(canonical));
            CHECK(read_file(canonical) == written(storage, UUID));
            CHECK(read_file(other) == written(storage, other_uuid));
        }
        const PhysicalPrinterStorage reloaded;
        CHECK(reloaded.all_printers().at(UUID).host == "copy.local");
    }
    SECTION("the file of the uuid exists")
    {
        write_file(canonical, stored_printer(UUID, "canonical.local").dump(2));
        write_file(copy, stored_printer(UUID, "copy.local").dump(2));
        const PhysicalPrinterStorage storage;
        REQUIRE(storage.all_printers().contains(UUID));
        // Which of the two wins depends on the order of the directory.
        const std::string host{storage.all_printers().at(UUID).host};
        CHECK((host == "canonical.local" || host == "copy.local"));
        CHECK_FALSE(fs::exists(copy));
        CHECK(read_file(canonical) == written(storage, UUID));
        CHECK(read_file(other) == written(storage, other_uuid));
    }
}

TEST_CASE_METHOD(
    StorageFixture,
    "A copy of a stored printer named by its uuid is kept as it is",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{file(UUID + ".json")};
    const fs::path copy{file(UUID + ".bak")};
    const std::string content{stored_printer(UUID, "copy.local").dump(4)};
    write_file(copy, content);
    {
        const PhysicalPrinterStorage storage;
        REQUIRE(storage.all_printers().contains(UUID));
        CHECK(storage.all_printers().at(UUID).host == "copy.local");
    }
    CHECK(read_file(copy) == content);
    CHECK_FALSE(fs::exists(canonical));
}

namespace {

/// The stored printer @p uuid of @p storage with another host, written longer than before.
PhysicalPrinterConfig with_host(const PhysicalPrinterStorage& storage, const std::string& host)
{
    PhysicalPrinterConfig printer = storage.all_printers().at(UUID);
    printer.host                  = host;
    return printer;
}

/// Whether a temporary file of a write (see Biz::Utils::write_file_atomically_with()) is left in
/// @p dir.
bool has_temporary_file(const fs::path& dir)
{
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        if (entry.path().filename().string().ends_with(".partial")) {
            return true;
        }
    }
    return false;
}

} // namespace

#ifndef _WIN32
TEST_CASE_METHOD(
    StorageFixture,
    "A printer whose save fails keeps its previous file",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{file(UUID + ".json")};
    const std::string previous{stored_printer(UUID, "previous.local").dump(2)};
    write_file(canonical, previous);
    PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(UUID));
    REQUIRE(read_file(canonical) == previous);

    {
        // The write fails part way, as on a full disk or when the application stops.
        const Tests::ScopedFileSizeLimit limit(previous.size() / 2);
        CHECK_FALSE(
            storage.save_or_create(with_host(storage, "a-longer-name-of-the-host.local"))
                .has_value()
        );
    }
    CHECK(storage.all_printers().at(UUID).host == "previous.local");
    CHECK(read_file(canonical) == previous);
    CHECK_FALSE(has_temporary_file(dir));
    const PhysicalPrinterStorage reloaded;
    REQUIRE(reloaded.all_printers().contains(UUID));
    CHECK(reloaded.all_printers().at(UUID).host == "previous.local");
}

TEST_CASE_METHOD(
    StorageFixture,
    "A saved printer file keeps its permissions",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{file(UUID + ".json")};
    write_file(canonical, stored_printer(UUID, "previous.local").dump(2));
    REQUIRE(::chmod(canonical.c_str(), S_IRUSR | S_IWUSR) == 0);
    PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(UUID));

    storage.save_or_create(with_host(storage, "saved.local"));
    CHECK(read_file(canonical) == written(storage, UUID));
    struct stat status;
    REQUIRE(::stat(canonical.c_str(), &status) == 0);
    CHECK((status.st_mode & 07777) == (S_IRUSR | S_IWUSR));
}

namespace {

/// Gives the owner all permissions on a path again when it goes out of scope.
struct RestoreOwnerPermissions
{
    fs::path path;

    ~RestoreOwnerPermissions()
    {
        boost::system::error_code ec;
        fs::permissions(path, fs::owner_all, ec);
    }
};

/// A printer folder of its own, whose permissions a test may take away.
struct OwnFolderFixture
{
    OwnFolderFixture()
    {
        fs::create_directories(dir);
    }

    Tests::TestTempDir temp;
    const fs::path dir{temp.path() / "physical_printer"};
    const fs::path canonical{dir / (UUID + ".json")};
};

} // namespace

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A printer whose file cannot be written is reported and kept as stored",
    "[PhysicalPrinterStorage]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser may write any file.");
    }
    const std::string previous{stored_printer(UUID, "previous.local").dump(2)};
    write_file(canonical, previous);
    PhysicalPrinterStorage storage{dir};
    REQUIRE(storage.all_printers().contains(UUID));

    // The user made the printer file read-only.
    const RestoreOwnerPermissions restore{canonical};
    fs::permissions(canonical, fs::owner_read);

    const auto saved = storage.save_or_create(with_host(storage, "saved.local"));
    CHECK_FALSE(saved.has_value());
    if (!saved.has_value()) {
        CHECK(saved.error().find(canonical.filename().string()) != std::string::npos);
    }
    // Nothing was written: memory keeps the printer as its file holds it.
    REQUIRE(storage.all_printers().contains(UUID));
    CHECK(storage.all_printers().at(UUID).host == "previous.local");
    CHECK(read_file(canonical) == previous);
    const PhysicalPrinterStorage reloaded{dir};
    REQUIRE(reloaded.all_printers().contains(UUID));
    CHECK(reloaded.all_printers().at(UUID).host == "previous.local");
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A new printer which cannot be written to a read-only folder is reported and not stored",
    "[PhysicalPrinterStorage]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser may create files in any folder.");
    }
    PhysicalPrinterStorage storage{dir};
    REQUIRE(storage.all_printers().empty());

    const RestoreOwnerPermissions restore{dir};
    fs::permissions(dir, fs::owner_read | fs::owner_exe);

    PhysicalPrinterConfig printer;
    printer.payload  = Slic3r::Biz::PhysicalPrinter::FileSystemExport{false};
    printer.name     = "New printer";
    const auto saved = storage.save_or_create(printer);
    CHECK_FALSE(saved.has_value());
    CHECK(storage.all_printers().empty());
    CHECK(fs::is_empty(dir));
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A printer whose file cannot be deleted is reported and kept",
    "[PhysicalPrinterStorage]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser may delete files in any folder.");
    }
    const std::string previous{stored_printer(UUID, "previous.local").dump(2)};
    write_file(canonical, previous);
    PhysicalPrinterStorage storage{dir};
    REQUIRE(storage.all_printers().contains(UUID));

    const RestoreOwnerPermissions restore{dir};
    fs::permissions(dir, fs::owner_read | fs::owner_exe);

    const auto removed = storage.remove_one(UUID);
    CHECK_FALSE(removed.has_value());
    CHECK(storage.all_printers().contains(UUID));
    CHECK(read_file(canonical) == previous);
    const PhysicalPrinterStorage reloaded{dir};
    CHECK(reloaded.all_printers().contains(UUID));
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A differently named printer file is kept while the file of its uuid cannot be written",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path copy{dir / "printer-backup.json"};
    const std::string content{stored_printer(UUID, "copy.local").dump(4)};
    write_file(copy, content);
    {
        // The file of the uuid cannot be written, as on a full disk.
        const Tests::ScopedFileSizeLimit limit(content.size() / 2);
        const PhysicalPrinterStorage storage{dir};
        REQUIRE(storage.all_printers().contains(UUID));
        CHECK(storage.all_printers().at(UUID).host == "copy.local");
    }
    // Not deleted before the printer is stored in the file of its uuid, so it is not lost.
    REQUIRE(fs::exists(copy));
    CHECK(read_file(copy) == content);
    CHECK_FALSE(fs::exists(canonical));

    const PhysicalPrinterStorage reloaded{dir};
    REQUIRE(reloaded.all_printers().contains(UUID));
    CHECK(reloaded.all_printers().at(UUID).host == "copy.local");
    CHECK_FALSE(fs::exists(copy));
    CHECK(read_file(canonical) == written(reloaded, UUID));
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A kept differently named printer file goes with a change or a removal of its printer",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path copy{dir / "printer-backup.json"};
    const std::string content{stored_printer(UUID, "copy.local").dump(4)};
    write_file(copy, content);
    std::optional<PhysicalPrinterStorage> storage;
    {
        // The file of the uuid cannot be written, as on a full disk, so the copy is kept.
        const Tests::ScopedFileSizeLimit limit(content.size() / 2);
        storage.emplace(dir);
    }
    REQUIRE(storage->all_printers().contains(UUID));
    REQUIRE(fs::exists(copy));
    REQUIRE_FALSE(fs::exists(canonical));

    SECTION("the printer is removed")
    {
        CHECK(storage->remove_one(UUID).has_value());
        CHECK_FALSE(storage->all_printers().contains(UUID));
        // Otherwise the printer is back at the next start.
        CHECK_FALSE(fs::exists(copy));
        const PhysicalPrinterStorage reloaded{dir};
        CHECK_FALSE(reloaded.all_printers().contains(UUID));
    }
    SECTION("the printer is changed")
    {
        const auto saved = storage->save_or_create(with_host(*storage, "edited.local"));
        CHECK(saved.has_value());
        CHECK(storage->all_printers().at(UUID).host == "edited.local");
        // Otherwise the next start may load the copy in place of the change.
        CHECK_FALSE(fs::exists(copy));
        CHECK(read_file(canonical) == written(*storage, UUID));
        const PhysicalPrinterStorage reloaded{dir};
        REQUIRE(reloaded.all_printers().contains(UUID));
        CHECK(reloaded.all_printers().at(UUID).host == "edited.local");
    }
    SECTION("the change cannot be written once the copy is deleted")
    {
        const std::string long_host(1000, 'h');
        {
            // Room for the printer as it is held, not for the change.
            const Tests::ScopedFileSizeLimit limit(written(*storage, UUID).size() + 100);
            CHECK_FALSE(storage->save_or_create(with_host(*storage, long_host)).has_value());
        }
        CHECK(storage->all_printers().at(UUID).host == "copy.local");
        // The printer was written to the file of its uuid before the copy was deleted, so it is
        // still in a file.
        CHECK_FALSE(fs::exists(copy));
        CHECK(fs::exists(canonical));
        const PhysicalPrinterStorage reloaded{dir};
        REQUIRE(reloaded.all_printers().contains(UUID));
        CHECK(reloaded.all_printers().at(UUID).host == "copy.local");
    }
    SECTION("the printer is removed while the copy cannot be deleted")
    {
        if (::geteuid() == 0) {
            SKIP("The superuser may delete files in any folder.");
        }
        {
            const RestoreOwnerPermissions restore{dir};
            fs::permissions(dir, fs::owner_read | fs::owner_exe);
            const auto removed = storage->remove_one(UUID);
            CHECK_FALSE(removed.has_value());
            if (!removed.has_value()) {
                CHECK(removed.error().find(copy.filename().string()) != std::string::npos);
            }
            CHECK(storage->all_printers().contains(UUID));
            CHECK(fs::exists(copy));
        }
        // Deleted once it can be.
        CHECK(storage->remove_one(UUID).has_value());
        CHECK_FALSE(fs::exists(copy));
        const PhysicalPrinterStorage reloaded{dir};
        CHECK_FALSE(reloaded.all_printers().contains(UUID));
    }
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A change of a printer whose differently named copy cannot be deleted is reported",
    "[PhysicalPrinterStorage]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser may delete files in any folder.");
    }
    const fs::path copy{dir / "printer-backup.json"};
    write_file(canonical, stored_printer(UUID, "canonical.local").dump(2));
    write_file(copy, stored_printer(UUID, "copy.local").dump(2));
    std::optional<PhysicalPrinterStorage> storage;
    std::string loaded_host;
    {
        // A folder which allows no changes: the file of the uuid is written in place, the copy
        // cannot be deleted and is kept.
        const RestoreOwnerPermissions restore{dir};
        fs::permissions(dir, fs::owner_read | fs::owner_exe);
        storage.emplace(dir);
        REQUIRE(storage->all_printers().contains(UUID));
        loaded_host = storage->all_printers().at(UUID).host;
        REQUIRE(fs::exists(copy));
        CHECK(read_file(canonical) == written(*storage, UUID));

        const auto saved = storage->save_or_create(with_host(*storage, "edited.local"));
        CHECK_FALSE(saved.has_value());
        if (!saved.has_value()) {
            CHECK(saved.error().find(copy.filename().string()) != std::string::npos);
        }
        // Not changed, as the copy could bring the previous printer back at the next start.
        CHECK(storage->all_printers().at(UUID).host == loaded_host);
        CHECK(read_file(canonical) == written(*storage, UUID));
        CHECK(fs::exists(copy));
    }

    const auto saved = storage->save_or_create(with_host(*storage, "edited.local"));
    CHECK(saved.has_value());
    CHECK_FALSE(fs::exists(copy));
    const PhysicalPrinterStorage reloaded{dir};
    REQUIRE(reloaded.all_printers().contains(UUID));
    CHECK(reloaded.all_printers().at(UUID).host == "edited.local");
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A migrated printer whose file cannot be written is held as migrated",
    "[PhysicalPrinterStorage]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser may write any file.");
    }
    const std::string previous{stored_printer(UUID, "previous.local").dump(2)};
    write_file(canonical, previous);
    PhysicalPrinterStorage storage{dir};
    REQUIRE(storage.all_printers().contains(UUID));

    const RestoreOwnerPermissions restore{canonical};
    fs::permissions(canonical, fs::owner_read);

    const auto saved = storage.save_or_create(
        with_host(storage, "migrated.local"),
        PhysicalPrinterStorage::OnSaveFailure::KeepGiven
    );
    CHECK_FALSE(saved.has_value());
    // The migration is made again at the next start, the file keeps the printer as it was.
    REQUIRE(storage.all_printers().contains(UUID));
    CHECK(storage.all_printers().at(UUID).host == "migrated.local");
    CHECK(read_file(canonical) == previous);
}

TEST_CASE_METHOD(
    OwnFolderFixture,
    "A printer which cannot be converted to JSON is reported without its data",
    "[PhysicalPrinterStorage]"
)
{
    const std::string previous{stored_printer(UUID, "previous.local").dump(2)};
    write_file(canonical, previous);
    PhysicalPrinterStorage storage{dir};
    REQUIRE(storage.all_printers().contains(UUID));

    // Not valid UTF-8, which the JSON writer rejects with a message quoting the byte.
    const auto saved = storage.save_or_create(with_host(storage, "host-\xA7.local"));
    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error().find("json.exception") == std::string::npos);
    CHECK(saved.error().find("A7") == std::string::npos);
    CHECK(storage.all_printers().at(UUID).host == "previous.local");
    CHECK(read_file(canonical) == previous);
}
#endif

TEST_CASE_METHOD(
    StorageFixture,
    "A printer file whose name merely ends like a temporary file is loaded",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{file(UUID + ".json")};
    const fs::path recovered{file("office.partial")};
    write_file(recovered, stored_printer(UUID, "office.local").dump(2));

    const PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(UUID));
    CHECK(storage.all_printers().at(UUID).host == "office.local");
    CHECK(storage.load_failures().empty());
}

TEST_CASE_METHOD(
    StorageFixture,
    "A temporary file left by an interrupted save is not loaded",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{file(UUID + ".json")};
    const std::string content{stored_printer(UUID, "previous.local").dump(2)};
    write_file(canonical, content);
    // The temporary file of a save which stopped part way: at most 32 bytes of the file name, the
    // process id and a counter.
    const fs::path temporary{file((UUID + ".json").substr(0, 32) + ".1234-0.partial")};
    write_file(temporary, content.substr(0, content.size() / 2));

    const PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(UUID));
    CHECK(storage.all_printers().at(UUID).host == "previous.local");
    CHECK(storage.load_failures().empty());
    CHECK(read_file(canonical) == content);
}

#ifdef __linux__
namespace {

// The extended attributes which hold POSIX access control lists, see acl(5).
constexpr const char* access_acl  = "system.posix_acl_access";
constexpr const char* default_acl = "system.posix_acl_default";

/**
 * @brief An access control list in the extended attribute format: the owner may read and write,
 * the user `nobody` may read, the group and others nothing.
 */
std::string acl_with_nobody()
{
    std::string acl;
    const auto add = [&acl](const uint32_t value, const size_t size)
    {
        for (size_t i = 0; i < size; ++i) {
            acl += static_cast<char>((value >> (8 * i)) & 0xFF);
        }
    };
    const auto entry = [&add](const uint16_t tag, const uint16_t permissions, const uint32_t id)
    {
        add(tag, 2);
        add(permissions, 2);
        add(id, 4);
    };
    constexpr uint32_t undefined_id = 0xFFFFFFFF;
    add(2, 4); // version
    entry(0x01, 6, undefined_id); // owner
    entry(0x02, 4, 65534); // user nobody
    entry(0x04, 0, undefined_id); // group
    entry(0x10, 4, undefined_id); // mask
    entry(0x20, 0, undefined_id); // others
    return acl;
}

/**
 * @brief The extended attribute @p name of @p path, empty when there is none. Fails the test when it
 * cannot be read.
 */
std::string attribute(const fs::path& path, const char* name)
{
    const ssize_t size = ::getxattr(path.c_str(), name, nullptr, 0);
    if (size < 0) {
        REQUIRE(errno == ENODATA);
        return {};
    }
    std::string value(static_cast<size_t>(size), '\0');
    const ssize_t read = ::getxattr(path.c_str(), name, value.data(), value.size());
    REQUIRE(read >= 0);
    value.resize(static_cast<size_t>(read));
    return value;
}

bool set_attribute(const fs::path& path, const char* name, const std::string& value)
{
    return ::setxattr(path.c_str(), name, value.data(), value.size(), 0) == 0;
}

/**
 * A data folder of its own, so that the access control list of its printer folder can be changed.
 */
struct IsolatedStorageFixture
{
    IsolatedStorageFixture()
    {
        Slic3r::set_data_dir(temp.path().string());
        fs::create_directories(dir);
    }

    ~IsolatedStorageFixture()
    {
        Slic3r::set_data_dir(previous_data_dir);
    }

    Tests::TestTempDir temp;
    const std::string previous_data_dir{Slic3r::data_dir()};
    const fs::path dir{temp.path() / "physical_printer"};
};

} // namespace

TEST_CASE_METHOD(
    IsolatedStorageFixture,
    "A saved printer file keeps its access control list",
    "[PhysicalPrinterStorage]"
)
{
    const fs::path canonical{dir / (UUID + ".json")};
    write_file(canonical, stored_printer(UUID, "previous.local").dump(2));
    REQUIRE(::chmod(canonical.c_str(), S_IRUSR | S_IWUSR) == 0);
    PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(UUID));

    SECTION("the entries of the file stay")
    {
        const std::string acl = acl_with_nobody();
        if (!set_attribute(canonical, access_acl, acl)) {
            SKIP("Access control lists are not available.");
        }
        storage.save_or_create(with_host(storage, "saved.local"));
        CHECK(read_file(canonical) == written(storage, UUID));
        CHECK(attribute(canonical, access_acl) == acl);
    }

    SECTION("a file without entries gets none from a folder which gives new files access")
    {
        REQUIRE(attribute(canonical, access_acl).empty());
        if (!set_attribute(dir, default_acl, acl_with_nobody())) {
            SKIP("Access control lists are not available.");
        }
        // A new file of the folder would be readable by `nobody`.
        const fs::path other{dir / "other.txt"};
        write_file(other, "other");
        REQUIRE_FALSE(attribute(other, access_acl).empty());

        storage.save_or_create(with_host(storage, "saved.local"));
        CHECK(read_file(canonical) == written(storage, UUID));
        CHECK(attribute(canonical, access_acl).empty());
        struct stat status;
        REQUIRE(::stat(canonical.c_str(), &status) == 0);
        CHECK((status.st_mode & 07777) == (S_IRUSR | S_IWUSR));
    }
}

TEST_CASE_METHOD(
    IsolatedStorageFixture,
    "A printer in a folder which allows no new files is saved in place",
    "[PhysicalPrinterStorage]"
)
{
    if (::geteuid() == 0) {
        SKIP("The superuser may create files in any folder.");
    }
    const fs::path canonical{dir / (UUID + ".json")};
    write_file(canonical, stored_printer(UUID, "previous.local").dump(2));
    PhysicalPrinterStorage storage;
    REQUIRE(storage.all_printers().contains(UUID));

    // A managed profile: the printer file may be edited, but no file may be added to its folder.
    fs::permissions(dir, fs::owner_read | fs::owner_exe);

    struct RestorePermissions
    {
        fs::path dir;

        ~RestorePermissions()
        {
            fs::permissions(dir, fs::owner_all);
        }
    } restore{dir};

    storage.save_or_create(with_host(storage, "saved.local"));

    CHECK(read_file(canonical) == written(storage, UUID));
    CHECK(fs::hard_link_count(canonical) == 1);
    const PhysicalPrinterStorage reloaded;
    REQUIRE(reloaded.all_printers().contains(UUID));
    CHECK(reloaded.all_printers().at(UUID).host == "saved.local");
}
#endif
