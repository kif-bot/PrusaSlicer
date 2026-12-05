#include "Slic3r/Biz/ResultExport/SLA/Zipper.hpp"

#include "Slic3r/Log.hpp"
#include "Slic3r/TestUtils/TestTempDir.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/filesystem.hpp>

#include <cstdio>
#include <string>

using Slic3r::Biz::PrintHost::Sla::Zipper;

namespace fs = boost::filesystem;

#ifdef __linux__
namespace {
/**
 * @brief Tells whether this process holds the file open, by looking at its file descriptors.
 */
bool is_open_by_this_process(const fs::path& file)
{
    const fs::path canonical = fs::canonical(file);
    for (const fs::directory_entry& fd : fs::directory_iterator("/proc/self/fd")) {
        boost::system::error_code ec;
        const fs::path target = fs::read_symlink(fd.path(), ec);
        if (!ec && target == canonical) {
            return true;
        }
    }
    return false;
}
} // namespace

TEST_CASE("Zipper::finalize closes the archive file", "[ResultExport][SLA]")
{
    // Closing a written file may report a deferred write error. Only finalize() can pass it on to
    // the export, so finalize() and not the destructor has to close the file.
    const Tests::TestTempDir temp_dir;
    const fs::path path = temp_dir.path() / "result.sl1";

    Zipper zipper(path.string());
    zipper.add_entry("config.ini");
    zipper << "key = value\n";
    REQUIRE(is_open_by_this_process(path));

    zipper.finalize();

    CHECK_FALSE(is_open_by_this_process(path));
    // A second call has nothing left to do.
    CHECK_NOTHROW(zipper.finalize());
}
#endif

TEST_CASE(
    "Zipper destroyed without finalize still writes a complete archive",
    "[ResultExport][SLA]"
)
{
    const Tests::TestTempDir temp_dir;
    const fs::path path = temp_dir.path() / "result.sl1";
    {
        Zipper zipper(path.string());
        zipper.add_entry("config.ini");
        zipper << "key = value\n";
    }
    // The end of central directory record is the last thing written; its signature is PK\5\6.
    REQUIRE(fs::file_size(path) > 22);
    std::string tail(22, '\0');
    {
        std::FILE* f = std::fopen(path.string().c_str(), "rb");
        REQUIRE(f != nullptr);
        std::fseek(f, -22, SEEK_END);
        REQUIRE(std::fread(tail.data(), 1, tail.size(), f) == tail.size());
        std::fclose(f);
    }
    CHECK(tail.substr(0, 4) == std::string("PK\x05\x06", 4));
}
