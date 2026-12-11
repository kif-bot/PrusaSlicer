#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/Biz/Utils/FileLock.hpp"
#include "Slic3r/TestUtils/BeforeReplaceScope.hpp"
#include "Slic3r/TestUtils/LockAttemptScope.hpp"
#include "Slic3r/TestUtils/ScopedRenameFailure.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>

namespace fs = boost::filesystem;
using Slic3r::App::AppConfig;
using Slic3r::App::AppServices;
using FileState = Slic3r::App::AppConfigLoadReport::FileState;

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

    const fs::path& path() const
    {
        return m_dir;
    }

private:
    fs::path m_dir;
};

std::string read_file(const fs::path& path)
{
    boost::nowide::ifstream file(path.string(), std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& content)
{
    boost::nowide::ofstream file(path.string(), std::ios::binary | std::ios::trunc);
    file << content;
}

/** @brief A settings file which was cut short. */
const std::string damaged_settings = "{\"app_config_settings\": {";

/**
 * @brief Saves settings with "show_splash_screen" off to @p file and its backup, then damages the
 * file. The backup stays good.
 */
void save_then_damage(const fs::path& file)
{
    {
        const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config(file.string());
        app_config->set<bool>("show_splash_screen", false);
        REQUIRE(app_config->save());
    }
    write_file(file, damaged_settings);
}

using LockResult = tl::expected<Slic3r::Biz::Utils::FileLock, std::error_code>;

/**
 * @brief The second instance saves while the first one has read the settings file @p target and
 * written its backup, and is about to replace the file. Then the second instance saves again, as
 * periodically.
 */
void save_at_the_same_time(AppConfig& first, AppConfig& second, const fs::path& target)
{
    bool second_saved_in_between = false;
    {
        Tests::BeforeReplaceScope hook{
            target,
            [&]()
            {
                if (second_saved_in_between) {
                    return;
                }
                second_saved_in_between = true;
                // It may also find the file busy and keep its change for its next save.
                second.save();
            }
        };
        REQUIRE(first.save());
    }
    REQUIRE(second_saved_in_between);
    REQUIRE(second.save_if_changed());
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

    save_at_the_same_time(*first, *second, file);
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

#ifndef _WIN32
TEST_CASE(
    "Two profiles which link the same settings file keep each other's changes",
    "[AppConfig][ConcurrentSave]"
)
{
    TemporaryDir dir;
    const fs::path shared = dir.path() / "shared" / "PrusaSlicer.json";
    fs::create_directories(shared.parent_path());
    {
        const std::unique_ptr<AppConfig> first_start =
            AppConfig::create_app_config(shared.string());
        REQUIRE(first_start->save());
    }
    // Each profile has its settings file as a link to the shared one.
    const fs::path first_file  = dir.path() / "first" / "PrusaSlicer.json";
    const fs::path second_file = dir.path() / "second" / "PrusaSlicer.json";
    for (const fs::path& file : {first_file, second_file}) {
        fs::create_directories(file.parent_path());
        fs::create_symlink(shared, file);
    }
    std::unique_ptr<AppConfig> first  = AppConfig::create_app_config(first_file.string());
    std::unique_ptr<AppConfig> second = AppConfig::create_app_config(second_file.string());
    first->set<bool>("show_splash_screen", false);
    second->set<bool>("restore_win_position", false);

    save_at_the_same_time(*first, *second, shared);
    first.reset();
    second.reset();

    CHECK(fs::is_symlink(first_file));
    CHECK(fs::is_symlink(second_file));
    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(shared.string());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
    CHECK_FALSE(restarted->get<bool>("restore_win_position"));
}
#endif

TEST_CASE(
    "A save which cannot lock the settings writes them only without lock support",
    "[AppConfig][ConcurrentSave]"
)
{
    TemporaryDir dir;
    const fs::path file                   = dir.settings_file();
    std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config(file.string());
    REQUIRE(app_config->save());
    const std::string saved = read_file(file);
    app_config->set<bool>("show_splash_screen", false);

    SECTION("A network share reports the lock of another instance as an error")
    {
        const LockResult other =
            Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        bool first_attempt = true;
        const Tests::LockAttemptScope hook{
            [&]()
            {
                const bool first = std::exchange(first_attempt, false);
                return first ? Tests::LockError::held_elsewhere : 0;
            }
        };
        CHECK_FALSE(app_config->save_if_changed());
        CHECK(read_file(file) == saved);
        CHECK(read_file(file.string() + ".bak") == saved);
    }

    SECTION("Another error")
    {
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::other; }};
        CHECK_FALSE(app_config->save_if_changed());
        CHECK(read_file(file) == saved);
        CHECK(read_file(file.string() + ".bak") == saved);
    }

#ifndef _WIN32
    SECTION("No free lock record while another instance holds the lock")
    {
        const LockResult other =
            Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::no_lock_resources; }};
        CHECK_FALSE(app_config->save_if_changed());
        CHECK(read_file(file) == saved);
        CHECK(read_file(file.string() + ".bak") == saved);
    }
#endif

    SECTION("No lock support reported by opening the lock file: not saved")
    {
        const Tests::LockAttemptScope hook{
            []() { return Tests::LockError::unsupported; },
            Tests::LockAttemptScope::Operation::Open
        };
        CHECK_FALSE(app_config->save_if_changed());
        CHECK(read_file(file) == saved);
        CHECK(read_file(file.string() + ".bak") == saved);
    }

    SECTION("A file system without locks: saved without the lock")
    {
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::unsupported; }};
        CHECK(app_config->save_if_changed());
        CHECK(read_file(file) != saved);
    }

    // The next save which gets the lock writes the change.
    CHECK(app_config->save_if_changed());
    app_config.reset();
    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}

TEST_CASE(
    "The last save of the settings waits longer for another instance",
    "[AppConfig][ConcurrentSave]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    // Owned by the services, as in the application.
    AppServices& services = AppServices::instance();
    services.set_app_config(AppConfig::create_app_config(file.string()));
    REQUIRE(services.app_config().save());
    services.app_config().set<bool>("show_splash_screen", false);

    // Another instance saves slowly: it holds the lock for longer than a periodic save waits, but
    // releases it within the wait of the last save.
    std::optional<LockResult> other =
        Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
    REQUIRE(other->has_value());
    std::thread other_instance{[&other]()
                               {
                                   std::this_thread::sleep_for(std::chrono::milliseconds{1500});
                                   other.reset();
                               }};
    // The save before the exit: the last one.
    const auto start = std::chrono::steady_clock::now();
    services.save_before_exit();
    const auto duration = std::chrono::steady_clock::now() - start;
    other_instance.join();
    CHECK(duration < std::chrono::seconds{5});

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}

TEST_CASE(
    "The saves before one exit wait for another instance once in all",
    "[AppConfig][ConcurrentSave]"
)
{
    TemporaryDir dir;
    const fs::path file   = dir.settings_file();
    AppServices& services = AppServices::instance();
    services.set_app_config(AppConfig::create_app_config(file.string()));
    REQUIRE(services.app_config().save());
    const std::string saved = read_file(file);
    services.app_config().set<bool>("show_splash_screen", false);

    // Another instance hangs in its save and keeps the lock.
    const LockResult other =
        Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
    REQUIRE(other.has_value());
    int attempts = 0;
    const Tests::LockAttemptScope count{[&attempts]()
                                        {
                                            ++attempts;
                                            return 0;
                                        }};

    // The desktop application, then main(): the first call waits for the whole budget.
    auto start = std::chrono::steady_clock::now();
    services.save_before_exit();
    const auto first_wait = std::chrono::steady_clock::now() - start;
    CHECK(first_wait >= std::chrono::milliseconds{4900});
    CHECK(first_wait < std::chrono::seconds{8});
    const int first_attempts = attempts;
    CHECK(first_attempts > 1);

    // The second one has nothing left: it neither waits nor attempts again.
    start = std::chrono::steady_clock::now();
    services.save_before_exit();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{1});
    CHECK(attempts == first_attempts);
    CHECK(read_file(file) == saved);
}

#ifdef __linux__
TEST_CASE(
    "A start which moves a damaged settings file aside moves only the file it read",
    "[AppConfig][ConcurrentSave][Recovery]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    // Another instance runs; then the settings file is damaged.
    {
        const std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config(file.string());
        first_start->set<bool>("show_splash_screen", false);
        REQUIRE(first_start->save());
    }
    std::unique_ptr<AppConfig> other = AppConfig::create_app_config(file.string());
    write_file(file, damaged_settings);
    other->set<bool>("restore_win_position", false);

    // This instance starts. It has read the damaged file and is about to move it aside, when the
    // other instance saves its change.
    std::unique_ptr<AppConfig> starting;
    {
        const Tests::ScopedBeforeRename other_saves{
            dir.path(),
            ".damaged-",
            [&other]()
            {
                // It may also find the settings locked and keep its change for its next save.
                other->save();
            }
        };
        starting = AppConfig::create_app_config(file.string());
        REQUIRE(other_saves.has_run());
    }

    const Slic3r::App::AppConfigLoadReport& report = starting->load_report();
    CHECK(report.file_state == FileState::RestoredFromBackup);
    CHECK_FALSE(starting->get<bool>("show_splash_screen"));
    REQUIRE(report.kept_copies.size() == 1);
    // What was moved aside is the damaged file this instance read, not the other instance's save.
    CHECK(read_file(dir.path() / report.kept_copies[0]) == damaged_settings);

    // The periodic saves of both instances.
    REQUIRE(other->save_if_changed());
    REQUIRE(starting->save_if_changed());
    other.reset();
    starting.reset();

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK(restarted->load_report().empty());
    // The other instance's change stays in the settings.
    CHECK_FALSE(restarted->get<bool>("restore_win_position"));
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}
#endif

TEST_CASE(
    "A start which cannot lock the settings copies a damaged file and does not move it",
    "[AppConfig][ConcurrentSave][Recovery]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    save_then_damage(file);

    // Another instance holds the lock while this one starts: it saves, or hangs in its save.
    std::unique_ptr<AppConfig> starting;
    {
        const LockResult other =
            Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        const auto start = std::chrono::steady_clock::now();
        starting         = AppConfig::create_app_config(file.string());
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds{5});
    }

    const Slic3r::App::AppConfigLoadReport& report = starting->load_report();
    CHECK(report.file_state == FileState::RestoredFromBackup);
    CHECK_FALSE(report.saving_disabled);
    CHECK_FALSE(starting->get<bool>("show_splash_screen"));
    REQUIRE(report.kept_copies.size() == 1);
    CHECK(read_file(dir.path() / report.kept_copies[0]) == damaged_settings);
    // Not moved: it may be a good file which the other instance has just saved.
    CHECK(read_file(file) == damaged_settings);

    // The first save writes the settings over it.
    REQUIRE(starting->save_if_changed());
    starting.reset();
    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK(restarted->load_report().empty());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}

TEST_CASE(
    "A start without the lock for another reason copies a damaged file and does not move it",
    "[AppConfig][ConcurrentSave][Recovery]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    save_then_damage(file);
    const fs::path lock_file = file.string() + ".lock";

    std::unique_ptr<AppConfig> starting;
    SECTION("The lock file cannot be opened")
    {
        // A folder in place of the lock file, which the first save created.
        fs::remove(lock_file);
        fs::create_directories(lock_file);
        starting = AppConfig::create_app_config(file.string());
        // A save cannot take the lock either: the change stays unsaved.
        CHECK_FALSE(starting->save_if_changed());
        CHECK(read_file(file) == damaged_settings);
        fs::remove(lock_file);
    }
    SECTION("The link of the settings cannot be followed")
    {
        const Tests::LockAttemptScope hook{
            []() { return Tests::LockError::other; },
            Tests::LockAttemptScope::Operation::ResolveLink
        };
        starting = AppConfig::create_app_config(file.string());
    }
    SECTION("The file system has no locks")
    {
        const Tests::LockAttemptScope hook{[]() { return Tests::LockError::unsupported; }};
        starting = AppConfig::create_app_config(file.string());
    }

    const Slic3r::App::AppConfigLoadReport& report = starting->load_report();
    CHECK(report.file_state == FileState::RestoredFromBackup);
    CHECK_FALSE(report.saving_disabled);
    CHECK_FALSE(starting->get<bool>("show_splash_screen"));
    REQUIRE(report.kept_copies.size() == 1);
    CHECK(read_file(dir.path() / report.kept_copies[0]) == damaged_settings);
    // Copied, not moved.
    CHECK(read_file(file) == damaged_settings);

    // The first save which gets the lock writes the settings over it.
    REQUIRE(starting->save_if_changed());
    starting.reset();
    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK(restarted->load_report().empty());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}

#ifndef _WIN32
TEST_CASE(
    "A start locks the settings file which a link points to",
    "[AppConfig][ConcurrentSave][Recovery]"
)
{
    TemporaryDir dir;
    const fs::path shared = dir.path() / "shared" / "PrusaSlicer.json";
    fs::create_directories(shared.parent_path());
    {
        const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config(shared.string());
        app_config->set<bool>("show_splash_screen", false);
        REQUIRE(app_config->save());
    }
    // The settings file of the profile is a link to the shared one.
    const fs::path file = dir.path() / "profile" / "PrusaSlicer.json";
    fs::create_directories(file.parent_path());
    fs::create_symlink(shared, file);

    int attempts = 0;
    const Tests::LockAttemptScope count{
        [&attempts]()
        {
            ++attempts;
            return 0;
        }
    };
    std::unique_ptr<AppConfig> starting;
    SECTION("Another instance holds the lock of the shared file: the start waits for it")
    {
        const LockResult other = Slic3r::Biz::Utils::FileLock::
            acquire(shared.string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        attempts         = 0;
        const auto start = std::chrono::steady_clock::now();
        starting         = AppConfig::create_app_config(file.string());
        CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds{400});
        CHECK(attempts > 1);
    }
    SECTION("A lock beside the link is not the lock of the settings")
    {
        const LockResult other =
            Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
        REQUIRE(other.has_value());
        attempts = 0;
        starting = AppConfig::create_app_config(file.string());
        CHECK(attempts == 1);
    }
    CHECK(starting->load_report().empty());
    CHECK_FALSE(starting->get<bool>("show_splash_screen"));
    CHECK(fs::is_symlink(file));
}
#endif

TEST_CASE(
    "A start which finds the settings locked loads a good settings file",
    "[AppConfig][ConcurrentSave][Recovery]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    {
        const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config(file.string());
        app_config->set<bool>("show_splash_screen", false);
        REQUIRE(app_config->save());
    }
    const std::string saved = read_file(file);

    const LockResult other =
        Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
    REQUIRE(other.has_value());
    const std::unique_ptr<AppConfig> starting = AppConfig::create_app_config(file.string());
    CHECK(starting->load_report().empty());
    CHECK_FALSE(starting->get<bool>("show_splash_screen"));
    CHECK(read_file(file) == saved);
}

TEST_CASE(
    "A start which moves a damaged settings file aside keeps a copy and tells it",
    "[AppConfig][ConcurrentSave][Recovery]"
)
{
    TemporaryDir dir;
    const fs::path file = dir.settings_file();
    save_then_damage(file);

    std::unique_ptr<AppConfig> starting = AppConfig::create_app_config(file.string());
    // What the startup dialog tells the user.
    const Slic3r::App::AppConfigLoadReport& report = starting->load_report();
    CHECK(report.file_state == FileState::RestoredFromBackup);
    CHECK_FALSE(report.saving_disabled);
    CHECK_FALSE(starting->get<bool>("show_splash_screen"));
    REQUIRE(report.kept_copies.size() == 1);
    CHECK(read_file(dir.path() / report.kept_copies[0]) == damaged_settings);
    CHECK_FALSE(fs::exists(file));

    // The startup has released the lock: another instance gets it at once, and this instance's
    // own first save is not held back by it.
    {
        const LockResult other =
            Slic3r::Biz::Utils::FileLock::acquire(file.string() + ".lock", std::chrono::seconds{0});
        CHECK(other.has_value());
    }
    REQUIRE(starting->save_if_changed());
    starting.reset();
    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config(file.string());
    CHECK(restarted->load_report().empty());
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}
