#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp"
#include "Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/TestUtils/TestData.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <iterator>
#include <set>
#include <string>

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
