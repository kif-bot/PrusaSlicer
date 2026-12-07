#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"
#include "Slic3r/TestUtils/BeforeReplaceScope.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <iterator>
#include <memory>
#include <optional>
#include <string>

namespace fs = boost::filesystem;
using Slic3r::App::AppConfig;

namespace {

class TemporaryDir
{
public:
    TemporaryDir() :
        m_dir{fs::temp_directory_path() / fs::unique_path("appconfig-concurrent-%%%%-%%%%-%%%%")}
    {
        fs::create_directories(m_dir);
    }

    ~TemporaryDir()
    {
        boost::system::error_code ignored;
        fs::remove_all(m_dir, ignored);
    }

    fs::path settings_file() const
    {
        return m_dir / "PrusaSlicer.json";
    }

private:
    fs::path m_dir;
};

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE(
    "Two instances which save at the same time keep each other's changes",
    "[AppConfig][ConcurrentSave]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    {
        const std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config(file.string());
        REQUIRE(first_start->save());
    }
    std::unique_ptr<AppConfig> first  = AppConfig::create_app_config(file.string());
    std::unique_ptr<AppConfig> second = AppConfig::create_app_config(file.string());
    first->set<bool>("show_splash_screen", false);
    second->set<bool>("restore_win_position", false);

    // The second instance saves while the first one has read the file and written the backup, and
    // is about to replace the file.
    bool second_saved_in_between = false;
    {
        Tests::BeforeReplaceScope hook{
            [&](const fs::path& path)
            {
                if (second_saved_in_between || path.filename() != file.filename()) {
                    return;
                }
                second_saved_in_between = true;
                // It may also find the file busy and keep its change for its next save.
                second->save();
            }
        };
        REQUIRE(first->save());
    }
    REQUIRE(second_saved_in_between);
    // The periodic save of the second instance.
    REQUIRE(second->save_if_changed());
    first.reset();
    second.reset();

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
    CHECK_FALSE(restarted->get<bool>("restore_win_position"));
    // The backup is not left with another version than the file.
    CHECK(read_file(file.string() + ".bak") == read_file(file));
}

TEST_CASE(
    "A save which finds the settings locked keeps the change for the next save",
    "[AppConfig][ConcurrentSave]"
)
{
    TemporaryDir dir;
    const fs::path file                   = dir.settings_file();
    std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config(file.string());
    REQUIRE(app_config->save());
    const std::string saved = read_file(file);

    // Another instance holds the lock and does not finish its save (it hangs).
    std::optional<tl::expected<Slic3r::Biz::Utils::FileLock, std::error_code>> other =
        Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
    REQUIRE(other->has_value());

    app_config->set<bool>("show_splash_screen", false);
    const auto start = std::chrono::steady_clock::now();
    CHECK_FALSE(app_config->save_if_changed());
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
    CHECK(read_file(file) == saved);
    CHECK(read_file(file.string() + ".bak") == saved);

    // The other instance goes on, or ends: the next periodic save writes the change.
    other.reset();
    CHECK(app_config->save_if_changed());
    app_config.reset();

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}
