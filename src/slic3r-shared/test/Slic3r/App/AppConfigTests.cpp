#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>

#include <iterator>
#include <string>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

using Slic3r::App::AccountService;
using Slic3r::Biz::Network::ServiceMode;

TEST_CASE("The two service switches decide the active account service", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    if (!app_config.is_webkit_available()) {
        CHECK(app_config.account_service() == AccountService::None);
        CHECK_FALSE(app_config.is_account_service_enabled());
        CHECK_FALSE(app_config.is_account_usable());
        SKIP("Prusa Account needs WebKit.");
    }

    CHECK(app_config.get<bool>("enable_connect_local"));
    CHECK(app_config.account_service() == AccountService::ConnectLocal);

    app_config.set<bool>("enable_connect_local", false);
    CHECK(app_config.account_service() == AccountService::None);
    CHECK_FALSE(app_config.is_account_service_enabled());
    CHECK_FALSE(app_config.are_both_account_services_enabled());
    CHECK(app_config.service_mode() == ServiceMode::Cloud);

    app_config.set<bool>("enable_prusa_account", true);
    CHECK(app_config.account_service() == AccountService::PrusaAccount);
    CHECK(app_config.is_account_service_enabled());
    CHECK(app_config.is_account_usable());
    CHECK_FALSE(app_config.are_both_account_services_enabled());

    app_config.set<AccountService>("account_service", AccountService::ConnectLocal);
    CHECK(app_config.account_service() == AccountService::PrusaAccount);

    app_config.set<bool>("enable_connect_local", true);
    CHECK(app_config.are_both_account_services_enabled());
    CHECK(app_config.account_service() == AccountService::ConnectLocal);
    CHECK(app_config.service_mode() == ServiceMode::ConnectLocal);

    app_config.set<AccountService>("account_service", AccountService::PrusaAccount);
    CHECK(app_config.account_service() == AccountService::PrusaAccount);
    CHECK(app_config.service_mode() == ServiceMode::Cloud);

    app_config.set<bool>("enable_prusa_account", false);
    CHECK(app_config.account_service() == AccountService::ConnectLocal);
    CHECK(app_config.is_account_service_enabled());

    app_config.set<bool>("enable_connect_local", false);
    CHECK(app_config.account_service() == AccountService::None);
    CHECK_FALSE(app_config.is_account_service_enabled());
}

TEST_CASE("The on-premise service is usable only with a valid server", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    if (!app_config.is_webkit_available()) {
        SKIP("Prusa Account needs WebKit.");
    }

    app_config.set<bool>("enable_connect_local", true);
    app_config.set<std::string>("connect_local_url", "");
    CHECK(app_config.is_account_service_enabled());
    CHECK_FALSE(app_config.is_account_usable());

    app_config.set<std::string>("connect_local_url", "not a url");
    CHECK_FALSE(app_config.is_account_usable());

    app_config.set<std::string>("connect_local_url", "http://192.168.1.10:8080");
    CHECK(app_config.is_account_usable());
}

TEST_CASE("A config with one account service choice is split into the two switches", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    if (!app_config.is_webkit_available()) {
        SKIP("Prusa Account needs WebKit.");
    }
    app_config.set<bool>("account_service_migrated", true);

    SECTION("on-premise was chosen")
    {
        app_config.set<AccountService>("account_service", AccountService::ConnectLocal);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK_FALSE(app_config.get<bool>("enable_prusa_account"));
        CHECK(app_config.get<bool>("enable_connect_local"));
        CHECK(app_config.account_service() == AccountService::ConnectLocal);
    }
    SECTION("the Prusa Account was chosen")
    {
        app_config.set<AccountService>("account_service", AccountService::PrusaAccount);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK(app_config.get<bool>("enable_prusa_account"));
        CHECK(app_config.get<bool>("enable_connect_local"));
        CHECK(app_config.account_service() == AccountService::PrusaAccount);
    }
    SECTION("no account was chosen")
    {
        app_config.set<AccountService>("account_service", AccountService::None);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK_FALSE(app_config.get<bool>("enable_prusa_account"));
        CHECK(app_config.account_service() == AccountService::ConnectLocal);
    }

    CHECK(app_config.get<bool>("account_services_split"));
}

TEST_CASE("A released config keeps its account switch and gets on-premise enabled", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    if (!app_config.is_webkit_available()) {
        SKIP("Prusa Account needs WebKit.");
    }

    SECTION("the Prusa Account was off")
    {
        app_config.set<bool>("enable_connect_local", false);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK_FALSE(app_config.get<bool>("enable_prusa_account"));
        CHECK(app_config.get<bool>("enable_connect_local"));
        CHECK(app_config.account_service() == AccountService::ConnectLocal);
        return;
    }

    app_config.set<bool>("enable_prusa_account", true);
    app_config.set<bool>("enable_connect_local", false);
    Slic3r::App::AppConfig::handle_legacy_config(app_config);
    CHECK(app_config.get<bool>("enable_connect_local"));
    CHECK(app_config.account_service() == AccountService::PrusaAccount);

    app_config.set<bool>("enable_connect_local", true);
    app_config.set<AccountService>("account_service", AccountService::ConnectLocal);
    Slic3r::App::AppConfig::handle_legacy_config(app_config);
    CHECK(app_config.account_service() == AccountService::ConnectLocal);
}

TEST_CASE("The load report says what was not loaded and where the file was kept", "[AppConfig]")
{
    namespace fs       = boost::filesystem;
    using FileState    = Slic3r::App::AppConfigLoadReport::FileState;
    const fs::path dir = fs::temp_directory_path() / fs::unique_path("appconfig-report-%%%%-%%%%");
    fs::create_directories(dir);
    const fs::path file = dir / "PrusaSlicer.json";
    const auto write    = [](const fs::path& path, const std::string& content)
    {
        boost::nowide::ofstream stream(path.string(), std::ios::binary | std::ios::trunc);
        stream << content;
    };
    const auto read = [](const fs::path& path)
    {
        boost::nowide::ifstream stream(path.string(), std::ios::binary);
        return std::
            string{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    };

    SECTION("no file yet")
    {
        const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
        CHECK(app_config->load_report().empty());
    }
    SECTION("a file and its backup, both written by a save")
    {
        {
            const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
            app_config->set<bool>("show_splash_screen", false);
            REQUIRE(app_config->save());
        }
        CHECK(fs::exists(dir / "PrusaSlicer.json.bak"));
        const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
        CHECK(app_config->load_report().empty());

        SECTION("the file is damaged")
        {
            write(file, "{\"app_config_settings\": {");
            const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
            const Slic3r::App::AppConfigLoadReport& report = restored->load_report();
            CHECK(report.file_state == FileState::RestoredFromBackup);
            CHECK_FALSE(restored->get<bool>("show_splash_screen"));
            // Only the damaged file: the backup was loaded in full.
            REQUIRE(report.kept_copies.size() == 1);
            CHECK(read(dir / report.kept_copies[0]) == "{\"app_config_settings\": {");
            CHECK_FALSE(fs::exists(file));
            CHECK_FALSE(report.saving_disabled);

            REQUIRE(restored->save());
            const auto restarted = Slic3r::App::AppConfig::create_app_config(file.string());
            CHECK(restarted->load_report().empty());
            CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
        }
#ifndef _WIN32
        SECTION("the file is damaged and read-only")
        {
            if (::geteuid() == 0) {
                SKIP("The file permissions do not apply to root.");
            }
            write(file, "{\"app_config_settings\": {");
            fs::permissions(file, fs::owner_read);
            const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
            const Slic3r::App::AppConfigLoadReport& report = restored->load_report();
            CHECK(report.file_state == FileState::RestoredFromBackup);
            CHECK_FALSE(restored->get<bool>("show_splash_screen"));
            REQUIRE(report.kept_copies.size() == 1);
            CHECK(read(dir / report.kept_copies[0]) == "{\"app_config_settings\": {");
            // The read-only file stays where it is, unchanged, and is not replaced by a save.
            // The backup, the only good copy of the settings, stays too.
            const std::string backup = read(dir / "PrusaSlicer.json.bak");
            restored->set<bool>("show_splash_screen", true);
            CHECK_FALSE(restored->save_if_changed());
            CHECK(read(file) == "{\"app_config_settings\": {");
            CHECK((fs::status(file).permissions() & fs::all_all) == fs::owner_read);
            CHECK(read(dir / "PrusaSlicer.json.bak") == backup);
            const auto restarted = Slic3r::App::AppConfig::create_app_config(file.string());
            CHECK(restarted->load_report().file_state == FileState::RestoredFromBackup);
            CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
            fs::permissions(file, fs::owner_read | fs::owner_write);
        }
#endif
        SECTION("the file and its backup are damaged")
        {
            write(file, "not json");
            write(dir / "PrusaSlicer.json.bak", "{");
            const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
            const Slic3r::App::AppConfigLoadReport& report = restored->load_report();
            CHECK(report.file_state == FileState::Unreadable);
            CHECK(restored->get<bool>("show_splash_screen"));
            REQUIRE(report.kept_copies.size() == 2);
            CHECK(read(dir / report.kept_copies[0]) == "not json");
            CHECK(read(dir / report.kept_copies[1]) == "{");
        }
        SECTION("the file is missing and its backup is damaged")
        {
            fs::remove(file);
            write(dir / "PrusaSlicer.json.bak", "{\"app_config_settings\": {\"show_splash");
            const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
            const Slic3r::App::AppConfigLoadReport& report = restored->load_report();
            CHECK(report.file_state == FileState::Unreadable);
            REQUIRE(report.kept_copies.size() == 1);
            CHECK(read(dir / report.kept_copies[0]) == "{\"app_config_settings\": {\"show_splash");
        }
        SECTION("the file is missing and its backup has a value which cannot be read")
        {
            fs::remove(file);
            const std::string backup =
                "{\"app_config_settings\": {\"show_splash_screen\": false, \"theme\": 7}}";
            write(dir / "PrusaSlicer.json.bak", backup);
            const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
            const Slic3r::App::AppConfigLoadReport& report = restored->load_report();
            CHECK(report.file_state == FileState::RestoredFromBackup);
            CHECK_FALSE(restored->get<bool>("show_splash_screen"));
            CHECK(report.unreadable_keys == std::vector<std::string>{"theme"});
            REQUIRE(report.kept_copies.size() == 1);
            CHECK(read(dir / report.kept_copies[0]) == backup);
        }
        SECTION("the file has a value which cannot be read and the backup differs")
        {
            const std::string backup = read(dir / "PrusaSlicer.json.bak");
            write(file, "{\"app_config_settings\": {\"initialized\": \"yes\"}}");
            const auto loaded = Slic3r::App::AppConfig::create_app_config(file.string());
            const Slic3r::App::AppConfigLoadReport& report = loaded->load_report();
            CHECK(report.file_state == FileState::Loaded);
            CHECK(report.unreadable_keys == std::vector<std::string>{"initialized"});
            // The backup may hold the value which could not be read, it is kept too.
            REQUIRE(report.kept_copies.size() == 2);
            CHECK(read(dir / report.kept_copies[1]) == backup);
        }
    }
#ifndef _WIN32
    SECTION("a linked settings file which is damaged")
    {
        {
            const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
            app_config->set<bool>("show_splash_screen", false);
            REQUIRE(app_config->save());
        }
        // The settings file is shared through a link, and the shared file is cut short.
        const fs::path shared = dir / "shared.json";
        fs::rename(file, shared);
        fs::create_symlink(shared, file);
        write(shared, "{\"app_config_settings\": {");

        const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
        const Slic3r::App::AppConfigLoadReport& report = restored->load_report();
        CHECK(report.file_state == FileState::RestoredFromBackup);
        // The link stays, the copy holds the content of the shared file.
        CHECK(fs::is_symlink(file));
        REQUIRE(report.kept_copies.size() == 1);
        CHECK_FALSE(fs::is_symlink(dir / report.kept_copies[0]));
        CHECK(read(dir / report.kept_copies[0]) == "{\"app_config_settings\": {");

        REQUIRE(restored->save());
        CHECK(fs::is_symlink(file));
        const auto restarted = Slic3r::App::AppConfig::create_app_config(shared.string());
        CHECK(restarted->load_report().unreadable_keys.empty());
        CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
    }
    SECTION("a linked settings file which is JSON but no settings file")
    {
        {
            const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
            app_config->set<bool>("show_splash_screen", false);
            REQUIRE(app_config->save());
        }
        const fs::path shared = dir / "shared.json";
        fs::rename(file, shared);
        fs::create_symlink(shared, file);
        write(shared, "{\"app_config_settings\": false}");

        {
            const auto restored = Slic3r::App::AppConfig::create_app_config(file.string());
            CHECK(restored->load_report().file_state == FileState::RestoredFromBackup);
            // The repair without any change: the restored settings, not the rejected file.
            REQUIRE(restored->save_if_changed());
        }
        const auto restarted = Slic3r::App::AppConfig::create_app_config(file.string());
        CHECK(restarted->load_report().empty());
        CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
        CHECK(fs::is_symlink(file));
    }
    SECTION("a copy of a file which was not fully loaded cannot be made")
    {
        if (::geteuid() == 0) {
            SKIP("The folder permissions do not apply to root.");
        }
        const std::string original = "{\"app_config_settings\": {\"theme\": \"no-such-theme\"}}";
        write(file, original);
        fs::permissions(dir, fs::owner_read | fs::owner_exe);
        const auto app_config      = Slic3r::App::AppConfig::create_app_config(file.string());
        const bool saving_disabled = app_config->load_report().saving_disabled;
        app_config->set<bool>("show_splash_screen", false);
        const bool saved = app_config->save();
        fs::permissions(dir, fs::owner_all);
        CHECK(saving_disabled);
        CHECK_FALSE(saved);
        CHECK(read(file) == original);
    }
#endif
    SECTION("fields of a dialog position which this version does not know are kept")
    {
        write(
            file,
            "{\"app_config_settings\": {}, \"app_settings_advanced\": {\"pinned_dialogs\": "
            "{\"Dialog\": {\"left\": 1, \"top\": 2, \"width\": 3, \"height\": 4, "
            "\"monitor\": \"second\"}}}}"
        );
        {
            const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
            app_config->set<bool>("show_splash_screen", false);
            REQUIRE(app_config->save());
        }
        CHECK(read(file).find("\"monitor\": \"second\"") != std::string::npos);
    }
    SECTION("the settings path is not a file")
    {
        fs::create_directories(file / "inside");
        const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
        const Slic3r::App::AppConfigLoadReport& report = app_config->load_report();
        CHECK(report.saving_disabled);
        CHECK_FALSE(report.empty());
        app_config->set<bool>("show_splash_screen", false);
        CHECK_FALSE(app_config->save());
        CHECK(fs::is_directory(file / "inside"));
    }
    SECTION("advanced settings which cannot be read are named one by one")
    {
        write(
            file,
            "{\"app_config_settings\": {}, \"app_settings_advanced\": {\"recent_projects\": 1, "
            "\"pinned_dialogs\": {\"Dialog\": 5}}}"
        );
        const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
        CHECK(
            app_config->load_report().unreadable_keys
            == std::vector<std::string>{
                "app_settings_advanced.recent_projects",
                "app_settings_advanced.pinned_dialogs"
            }
        );
    }
    SECTION("a value which cannot be read")
    {
        write(
            file,
            "{\"app_config_settings\": {\"theme\": \"no-such-theme\"}, \"app_settings_advanced\": 5}"
        );
        const auto app_config = Slic3r::App::AppConfig::create_app_config(file.string());
        const Slic3r::App::AppConfigLoadReport& report = app_config->load_report();
        CHECK(report.file_state == FileState::Loaded);
        CHECK(report.unreadable_keys == std::vector<std::string>{"theme", "app_settings_advanced"});
        REQUIRE(report.kept_copies.size() == 1);
        CHECK(fs::exists(dir / report.kept_copies[0]));
        CHECK(fs::exists(file));

        // The next save writes the default over the unreadable value (a copy holds it), so the
        // next start does not report it again.
        app_config->set<bool>("show_splash_screen", false);
        REQUIRE(app_config->save());
        const auto restarted = Slic3r::App::AppConfig::create_app_config(file.string());
        CHECK(restarted->load_report().empty());
    }

    boost::system::error_code ignored;
    fs::remove_all(dir, ignored);
}

TEST_CASE("The limits of the G-code post-processors are preferences", "[AppConfig][PostProcess]")
{
    using Slic3r::Domain::ConfigItemDef;
    Slic3r::App::AppConfig app_config;
    for (const char* key :
         {"post_process_timeout",
          "post_process_export_timeout",
          "post_process_memory_limit",
          "post_process_output_limit"})
    {
        INFO("preference " << key);
        const Slic3r::Domain::ConfigItem* item = app_config.get_config_box().find(key).item;
        REQUIRE(item != nullptr);
        const ConfigItemDef& def = item->def();
        // Shown on the Plugins page of the preferences.
        CHECK(def.category == ConfigItemDef::Category::AppConfig_Plugins);
        CHECK(def.option_group == ConfigItemDef::OptionGroup::AppConfig_Plugins_PostProcessing);
        CHECK(def.gui_type == ConfigItemDef::GUIType::spinbox);
        CHECK_FALSE(def.label.empty());
        // The tooltip tells what -1 and 0 mean.
        CHECK(def.tooltip.find("-1: default") != std::string::npos);
        CHECK(def.tooltip.find("0: unlimited") != std::string::npos);
        CHECK(def.units.size() == 1);
        // The spinbox accepts -1 (the default) and 0 (unlimited), nothing below.
        CHECK(def.min == -1.);
        REQUIRE(def.max.has_value());
        CHECK(*def.max > 0.);
        // A mistyped limit keeps the limit instead of setting 0 (unlimited).
        CHECK(def.keep_value_on_invalid_text);
        CHECK(item->get<int>() == -1);
    }
}
