#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/WX/FontManager.hpp"
#ifndef _WIN32
#include "Slic3r/TestUtils/ScopedFileSizeLimit.hpp"
#endif

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <set>
#include <string>
#include <vector>

using Slic3r::Biz::WX::FontManager;
using Slic3r::Domain::FontList;

namespace {
// The fonts shipped in the resources (see main.cpp) have the families "Inter" and "Noto Sans",
// each with bold and italic files.
const std::vector<wxString> INTER_AND_NOTO = {"Inter", "Noto Sans"};

class TempDataDir
{
public:
    TempDataDir() :
        m_path(
            boost::filesystem::temp_directory_path()
            / boost::filesystem::unique_path("font-manager-test-%%%%-%%%%")
        )
    {
        boost::filesystem::create_directories(m_path);
    }

    ~TempDataDir()
    {
        boost::system::error_code ec;
        boost::filesystem::remove_all(m_path, ec);
    }

    TempDataDir(const TempDataDir&)            = delete;
    TempDataDir& operator=(const TempDataDir&) = delete;

    const boost::filesystem::path& path() const
    {
        return m_path;
    }

private:
    boost::filesystem::path m_path;
};

wxArrayString to_array(const std::vector<wxString>& names)
{
    wxArrayString result;
    for (const wxString& name : names)
        result.Add(name);
    return result;
}

bool contains_family(const FontList& fonts, const std::string& family)
{
    return std::ranges::any_of(
        fonts,
        [&family](const Slic3r::Domain::FontDescriptor& font)
        { return font.name.starts_with(family); }
    );
}

bool has_unique_paths(const FontList& fonts)
{
    std::set<std::string> paths;
    for (const Slic3r::Domain::FontDescriptor& font : fonts)
        if (!paths.insert(font.path).second)
            return false;
    return true;
}
} // namespace

TEST_CASE("Font list follows the fonts installed while the application runs", "[FontManager]")
{
    const TempDataDir data_dir;
    std::vector<wxString> installed = INTER_AND_NOTO;
    FontManager manager(data_dir.path().string(), [&installed]() { return to_array(installed); });

    const FontList initial = manager.get_fonts();
    REQUIRE(contains_family(initial, "Inter"));
    REQUIRE(contains_family(initial, "Noto Sans"));
    REQUIRE(has_unique_paths(initial));

    // Uninstall one family.
    installed                      = {"Inter"};
    const FontList after_uninstall = manager.get_fonts();
    CHECK(contains_family(after_uninstall, "Inter"));
    CHECK_FALSE(contains_family(after_uninstall, "Noto Sans"));
    CHECK(has_unique_paths(after_uninstall));

    // Install it again.
    installed                    = INTER_AND_NOTO;
    const FontList after_install = manager.get_fonts();
    CHECK(after_install == initial);
}

TEST_CASE("Font list of unchanged fonts is read from the cache", "[FontManager]")
{
    const TempDataDir data_dir;
    const boost::filesystem::path cache_path = data_dir.path() / "fonts.cereal";

    FontList first_run;
    {
        FontManager manager(data_dir.path().string(), []() { return to_array(INTER_AND_NOTO); });
        first_run = manager.get_fonts();
    }
    REQUIRE(boost::filesystem::exists(cache_path));
    REQUIRE(contains_family(first_run, "Noto Sans"));

    // The cache is written only when the fonts are validated again, which is slow with many fonts.
    const std::time_t written_long_ago = 1000000000;
    boost::filesystem::last_write_time(cache_path, written_long_ago);

    std::vector<wxString> enumerated = INTER_AND_NOTO;
    SECTION("in the same order") {}
    SECTION("in another order")
    {
        std::ranges::reverse(enumerated);
    }

    FontManager manager(data_dir.path().string(), [&enumerated]() { return to_array(enumerated); });
    CHECK(manager.get_fonts() == first_run);
    CHECK(boost::filesystem::last_write_time(cache_path) == written_long_ago);
}

TEST_CASE(
    "Font list is validated again when a style is installed into a listed family",
    "[FontManager]"
)
{
    const TempDataDir data_dir;
    const boost::filesystem::path cache_path = data_dir.path() / "fonts.cereal";
    const auto enumerate                     = []() { return to_array(INTER_AND_NOTO); };
    {
        FontManager
            manager(data_dir.path().string(), enumerate, []() { return "Inter Regular\n"; });
        manager.get_fonts();
    }
    const std::time_t written_long_ago = 1000000000;
    boost::filesystem::last_write_time(cache_path, written_long_ago);

    // The next run lists the same families, one of them with a new style.
    FontManager manager(
        data_dir.path().string(),
        enumerate,
        []() { return "Inter Bold\nInter Regular\n"; }
    );
    CHECK(contains_family(manager.get_fonts(), "Inter"));
    CHECK(boost::filesystem::last_write_time(cache_path) != written_long_ago);
}

TEST_CASE("Font set signature lists the installed font files", "[FontManager]")
{
    // The fonts of the test configuration are the fonts shipped in the resources (see main.cpp).
    const std::string signature = FontManager::os_font_set_signature();
    CHECK(signature.find("NotoSans-Regular.ttf") != std::string::npos);
    CHECK(signature.find("NotoSans-Bold.ttf") != std::string::npos);
}

TEST_CASE("Font list cache of an older version is validated again", "[FontManager]")
{
    const TempDataDir data_dir;
    const boost::filesystem::path cache_path = data_dir.path() / "fonts.cereal";
    {
        // The binary archive starts with the version of the stored class.
        const std::uint32_t version_1 = 1;
        boost::nowide::ofstream file(cache_path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(&version_1), sizeof(version_1));
    }
    REQUIRE(boost::filesystem::file_size(cache_path) == sizeof(std::uint32_t));

    SECTION("with installed fonts")
    {
        FontManager manager(data_dir.path().string(), []() { return to_array(INTER_AND_NOTO); });
        CHECK(contains_family(manager.get_fonts(), "Noto Sans"));
    }
    SECTION("without installed fonts")
    {
        FontManager manager(
            data_dir.path().string(),
            []() { return wxArrayString(); },
            []() { return ""; }
        );
        CHECK(manager.get_fonts().empty());
    }
    // The cache is written again in the current version.
    CHECK(boost::filesystem::file_size(cache_path) > sizeof(std::uint32_t));
}

TEST_CASE("Font rejected before is validated again after a font change", "[FontManager]")
{
    const TempDataDir data_dir;
    const boost::filesystem::path cache_path = data_dir.path() / "fonts.cereal";
    {
        // Cache of the current version (binary archive) that rejects "Noto Sans", e.g. after its
        // file failed to open.
        boost::nowide::ofstream file(cache_path, std::ios::binary);
        const auto write_size = [&file](std::uint64_t size)
        { file.write(reinterpret_cast<const char*>(&size), sizeof(size)); };
        const std::uint32_t version = 2;
        file.write(reinterpret_cast<const char*>(&version), sizeof(version));
        write_size(0); // hash of another font set
        write_size(0); // fonts
        write_size(0); // valid face names
        const std::string rejected = "Noto Sans";
        write_size(1); // rejected face names
        write_size(rejected.size());
        file.write(rejected.data(), rejected.size());
    }

    // The font was repaired: the font set changed, its family name did not.
    FontManager manager(data_dir.path().string(), []() { return to_array(INTER_AND_NOTO); });
    CHECK(contains_family(manager.get_fonts(), "Noto Sans"));
}

#ifndef _WIN32
TEST_CASE("Font list cache which cannot be written is not kept", "[FontManager]")
{
    const TempDataDir data_dir;
    const boost::filesystem::path cache_path = data_dir.path() / "fonts.cereal";
    {
        FontManager manager(data_dir.path().string(), []() { return to_array({"Inter"}); });
        REQUIRE(contains_family(manager.get_fonts(), "Inter"));
    }
    REQUIRE(boost::filesystem::exists(cache_path));
    const boost::uintmax_t previous_size = boost::filesystem::file_size(cache_path);

    {
        // The cache of more fonts does not fit, as on a full disk.
        const Tests::ScopedFileSizeLimit limit(previous_size);
        FontManager manager(data_dir.path().string(), []() { return to_array(INTER_AND_NOTO); });
        CHECK(contains_family(manager.get_fonts(), "Noto Sans"));
    }
    // A partly written cache is not kept, and no temporary file is left behind.
    CHECK(boost::filesystem::is_empty(data_dir.path()));

    // The fonts are validated again and the cache is written.
    FontManager manager(data_dir.path().string(), []() { return to_array(INTER_AND_NOTO); });
    CHECK(contains_family(manager.get_fonts(), "Noto Sans"));
    CHECK(boost::filesystem::file_size(cache_path) > previous_size);
}
#endif
