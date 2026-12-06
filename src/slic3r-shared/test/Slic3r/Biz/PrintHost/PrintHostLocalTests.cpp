#include "Slic3r/Biz/PrintHost/PrintHostLocal.hpp"

#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <sstream>
#include <string>
#include <vector>

using namespace Slic3r::Biz;

namespace fs = boost::filesystem;

namespace {

/**
 * @brief Exports the given prepared file into the given destination.
 * @return The reported errors, the export failed when there is any.
 */
std::vector<std::string> export_file(const fs::path& source, const fs::path& dest)
{
    PrintHost::PrintHostJobData data{std::monostate{}, dest};
    data.source_path = source;
    const PrintHost::PrintHostLocal host(PhysicalPrinter::PhysicalPrinterConfig{}, std::move(data));

    std::vector<std::string> errors;
    const bool exported = host.perform(
        [](Network::IHttp::Progress, bool&) {},
        [](Network::IHttp::Retry, bool&) {},
        [&errors](std::string message) { errors.push_back(std::move(message)); },
        [](PrintHost::PrintHostJobInfoTag, std::string) {}
    );
    CHECK(exported == errors.empty());
    return errors;
}

} // namespace

TEST_CASE("Local export moves the prepared file into the destination", "[PrintHost]")
{
    const Tests::TestTempDir temp_dir;
    const fs::path source = temp_dir.path() / "prepared.gcode";
    const std::string content = "G1 X10\n";
    boost::nowide::ofstream(source.string(), std::ios::binary) << content;

    CHECK(export_file(source, temp_dir.path() / "result.gcode").empty());
    CHECK_FALSE(fs::exists(source));
    boost::nowide::ifstream exported((temp_dir.path() / "result.gcode").string(), std::ios::binary);
    std::ostringstream exported_content;
    exported_content << exported.rdbuf();
    CHECK(exported_content.str() == content);
}

TEST_CASE("Local export reports a prepared file that cannot be read", "[PrintHost]")
{
    const Tests::TestTempDir temp_dir;
    const fs::path source  = temp_dir.path() / "prepared.gcode";
    const std::string kind = GENERATE("missing", "empty", "folder");
    CAPTURE(kind);
    if (kind == "empty") {
        boost::nowide::ofstream(source.string()).close();
    } else if (kind == "folder") {
        fs::create_directory(source);
    }
    // "missing": for example removed from the temporary folder before the export ran.

    const std::vector<std::string> errors = export_file(source, temp_dir.path() / "result.gcode");

    CHECK(errors.size() == 1);
    CHECK_FALSE(fs::exists(temp_dir.path() / "result.gcode"));
}
