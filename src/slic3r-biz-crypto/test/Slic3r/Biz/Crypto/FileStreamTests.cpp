#include "Slic3r/Biz/Crypto/ContentProvider.hpp"
#include "Slic3r/Biz/Crypto/Types.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>

using namespace Slic3r::Biz::Crypto;
namespace fs = boost::filesystem;

namespace {

constexpr size_t buffer_size{16};

struct TempDir
{
    fs::path path{fs::temp_directory_path() / fs::unique_path("crypto-stream-%%%%-%%%%")};

    TempDir()
    {
        fs::create_directories(path);
    }

    ~TempDir()
    {
        boost::system::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary);
    file << content;
}

} // namespace

TEST_CASE("A file is streamed whole whatever its size", "[crypto]")
{
    const size_t size{GENERATE(
        size_t{0},
        size_t{1},
        buffer_size - 1,
        buffer_size,
        2 * buffer_size,
        2 * buffer_size + 3
    )};
    CAPTURE(size);
    TempDir dir;
    std::string content;
    for (size_t i = 0; i < size; ++i) {
        content += char('a' + i % 26);
    }
    write_file(dir.path / "file.txt", content);

    std::string streamed;
    const bool success{file_stream(
        (dir.path / "file.txt").string(),
        [&streamed](const BytesView bytes) { streamed.append(bytes.begin(), bytes.end()); },
        buffer_size
    )};
    CHECK(success);
    CHECK(streamed == content);
    CHECK(file_as_text((dir.path / "file.txt").string()) == content);

    const IContentProviderPtr provider{create_directory_source(dir.path.string())};
    CHECK(provider->file_as_text("file.txt") == content);
}

TEST_CASE("A file that cannot be read fails the stream", "[crypto]")
{
    TempDir dir;
    const auto ignore = [](const BytesView) {};
    CHECK_FALSE(file_stream((dir.path / "missing.txt").string(), ignore));
    // A directory opens on some platforms, reading it fails.
    fs::create_directories(dir.path / "directory");
    CHECK_FALSE(file_stream((dir.path / "directory").string(), ignore));
}

TEST_CASE("A stream without a buffer fails before it opens the file", "[crypto]")
{
    TempDir dir;
    write_file(dir.path / "file.txt", "content");
    size_t calls{0};
    const auto count = [&calls](const BytesView) { ++calls; };
    CHECK_FALSE(file_stream((dir.path / "file.txt").string(), count, 0));
    CHECK_FALSE(file_stream((dir.path / "missing.txt").string(), count, 0));
    CHECK(calls == 0);
}
