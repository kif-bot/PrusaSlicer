#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/Directories.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

// These tests use only AppConfig::create_app_config(), set(), get() and save() with a temporary
// data directory, so that they also build and run against the code before the settings file was
// written atomically and recovered.

namespace fs = boost::filesystem;
using Slic3r::App::AppConfig;
using Slic3r::App::AppSettingsAdvanced;

namespace {

const std::string settings_name{"app_config_settings"};

/**
 * @brief A temporary data directory for the lifetime of the object.
 */
class TemporaryDataDir
{
public:
    TemporaryDataDir() :
        m_previous{Slic3r::data_dir()},
        m_dir{fs::temp_directory_path() / fs::unique_path("appconfig-test-%%%%-%%%%-%%%%")}
    {
        fs::create_directories(m_dir / "shared_runtime");
        Slic3r::set_data_dir(m_dir.string());
    }

    ~TemporaryDataDir()
    {
        Slic3r::set_data_dir(m_previous);
        boost::system::error_code ignored;
        fs::remove_all(m_dir, ignored);
    }

    fs::path settings_dir() const
    {
        return m_dir / "shared_runtime";
    }

    fs::path settings_file() const
    {
        return settings_dir() / "PrusaSlicer.json";
    }

private:
    std::string m_previous;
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

/**
 * @brief The content of every file in @p dir.
 */
std::vector<std::string> file_contents(const fs::path& dir)
{
    std::vector<std::string> contents;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        if (fs::is_regular_file(entry.path())) {
            contents.push_back(read_file(entry.path()));
        }
    }
    return contents;
}

bool any_file_has_content(const fs::path& dir, const std::string& content)
{
    for (const std::string& file_content : file_contents(dir)) {
        if (file_content == content) {
            return true;
        }
    }
    return false;
}

/**
 * @brief A value different from @p value, valid for the definition of @p item. Fails the test
 * for a type it does not know, so that a setting of a new type gets a round trip too.
 */
Slic3r::Domain::ConfigValue changed_value(const Slic3r::Domain::ConfigItem& item)
{
    using namespace Slic3r::Domain;
    const ConfigItemDef& def = item.def();
    return item.visit(
        [&](const auto& value) -> ConfigValue
        {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, EnumWrapper>) {
                const EnumValueDefs& choices = value.def();
                REQUIRE(choices.size() > 1);
                const size_t index = (value.index_of_value(value.value()) + 1) % choices.size();
                return ConfigValue{EnumWrapper{choices[index].enum_value, value.type(), choices}};
            } else if constexpr (std::is_same_v<T, bool>) {
                return ConfigValue{!value};
            } else if constexpr (std::is_same_v<T, int>) {
                const bool at_max = def.max.has_value() && value + 1 > *def.max;
                return ConfigValue{at_max ? value - 1 : value + 1};
            } else if constexpr (std::is_same_v<T, double>) {
                const double min = def.min.value_or(value - 1.);
                const double max = def.max.value_or(value + 1.);
                for (const double candidate :
                     {value + 1., value - 1., (min + max) / 2., min, max}) {
                    if (candidate >= min
                        && candidate <= max
                        && !(ConfigValue{candidate} == ConfigValue{value}))
                    {
                        return ConfigValue{candidate};
                    }
                }
                FAIL("No changed value for the setting " << item.name());
                return ConfigValue{};
            } else if constexpr (std::is_same_v<T, std::string>) {
                return ConfigValue{std::string("round trip of ") + item.name()};
            } else if constexpr (std::is_same_v<T, std::vector<std::string>>) {
                return ConfigValue{std::vector<std::string>{"first " + item.name(), "second"}};
            } else {
                FAIL("No changed value for the type of the setting " << item.name());
                return ConfigValue{};
            }
        }
    );
}

/**
 * @brief Equal values. Enum values are compared by their serialized form, because their
 * definitions belong to the AppConfig instance.
 */
bool same_value(const Slic3r::Domain::ConfigValue& lhs, const Slic3r::Domain::ConfigValue& rhs)
{
    using Slic3r::Domain::EnumWrapper;
    if (lhs.holds_alternative<EnumWrapper>() && rhs.holds_alternative<EnumWrapper>()) {
        return lhs.visit(
            [&](const auto& left)
            {
                return rhs.visit(
                    [&](const auto& right)
                    {
                        if constexpr (std::is_same_v<std::decay_t<decltype(left)>, EnumWrapper>
                                      && std::is_same_v<std::decay_t<decltype(right)>, EnumWrapper>)
                        {
                            return left.get_string() == right.get_string();
                        }
                        return false;
                    }
                );
            }
        );
    }
    return lhs == rhs;
}

} // namespace

TEST_CASE("Every setting keeps a changed value after a restart", "[AppConfig][Persistence]")
{
    // Rewritten on every load on purpose, see AppConfig::handle_legacy_config(): the version, and
    // the markers of one-time migrations, which would run again when changed.
    const std::set<std::string>
        rewritten_on_load{"version", "account_services_split", "favorite_params_sla_added"};

    TemporaryDataDir data_dir;
    std::vector<std::pair<std::string, Slic3r::Domain::ConfigValue>> expected;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        for (Slic3r::Domain::ConfigItem& item : app_config->get_config_box_ptr()->items.all_items())
        {
            if (rewritten_on_load.contains(item.name())) {
                continue;
            }
            Slic3r::Domain::ConfigValue value = changed_value(item);
            INFO("setting " << item.name());
            REQUIRE_FALSE(value == item.value());
            item.set(value);
            expected.emplace_back(item.name(), value);
        }
        AppSettingsAdvanced& advanced      = app_config->app_settings_advanced();
        advanced.printer_favorite_presets  = {"printer-a", "printer-b"};
        advanced.material_favorite_presets = {"material-a"};
        // Projects which no longer exist are dropped on load, so these exist.
        write_file(data_dir.settings_dir() / "first.3mf", "");
        write_file(data_dir.settings_dir() / "second.3mf", "");
        advanced.recent_projects = {
            (data_dir.settings_dir() / "first.3mf").string(),
            (data_dir.settings_dir() / "second.3mf").string()
        };
        advanced.set_dialog_geometry("Dialog", {1.f, 2.f, 300.f, 400.f, true});
        REQUIRE(app_config->save());
    }

    // The settings which the issues of lost settings name must be among the persisted ones.
    std::vector<std::string> named_in_reports{"last_used_physical_printer", "initialized"};
    if (AppConfig{}.is_webkit_available()) {
        named_in_reports.insert(
            named_in_reports.end(),
            {"enable_prusa_account", "enable_connect_local", "account_service", "enable_printables"}
        );
    }
    for (const std::string& key : named_in_reports) {
        INFO("setting " << key);
        CHECK(std::ranges::any_of(expected, [&](const auto& entry) { return entry.first == key; }));
    }

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config();
    for (const auto& [key, value] : expected) {
        INFO("setting " << key);
        const Slic3r::Domain::ConfigItem* item = restarted->get_config_box().find(key).item;
        REQUIRE(item != nullptr);
        CHECK(same_value(item->value(), value));
    }
    const AppSettingsAdvanced& advanced = restarted->app_settings_advanced();
    CHECK(
        advanced.printer_favorite_presets
        == AppSettingsAdvanced::PrinterFavoritePresets{"printer-a", "printer-b"}
    );
    CHECK(
        advanced.material_favorite_presets
        == AppSettingsAdvanced::MaterialFavoritePresets{"material-a"}
    );
    CHECK(
        advanced.recent_projects
        == AppSettingsAdvanced::RecentProjects{
            (data_dir.settings_dir() / "first.3mf").string(),
            (data_dir.settings_dir() / "second.3mf").string()
        }
    );
    CHECK(advanced.dialog_geometry("Dialog").has_value());
}

TEST_CASE(
    "A settings file cut short by an interrupted save keeps the settings",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("show_splash_screen", false);
        app_config->set<std::string>("last_used_physical_printer", "printer-uuid");
        REQUIRE(app_config->save());
    }
    // What a save which truncates the file in place leaves when it is interrupted.
    const std::string complete  = read_file(data_dir.settings_file());
    const std::string cut_short = complete.substr(0, complete.size() / 2);
    write_file(data_dir.settings_file(), cut_short);

    {
        const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        CHECK_FALSE(app_config->get<bool>("show_splash_screen"));
        CHECK(app_config->get<std::string>("last_used_physical_printer") == "printer-uuid");
    }
    // The damaged file is kept for the user, not overwritten.
    CHECK(any_file_has_content(data_dir.settings_dir(), cut_short));
}

TEST_CASE("An empty settings file keeps the settings", "[AppConfig][Persistence]")
{
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("initialized", true);
        REQUIRE(app_config->save());
    }
    write_file(data_dir.settings_file(), "");

    const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
    CHECK(app_config->get<bool>("initialized"));
}

TEST_CASE(
    "Don't show again of the import offer of 2.x presets is kept",
    "[AppConfig][Persistence][LegacyImportOffer]"
)
{
    // The key of LegacyImport::OFFER_DISMISSED_KEY, spelled out so that the test builds on a base
    // without it.
    const std::string key{"legacy_preset_import_offer_dismissed"};
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        CHECK_FALSE(app_config->get<bool>(key));
        app_config->set<bool>(key, true);
        REQUIRE(app_config->save());
    }
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        CHECK(app_config->get<bool>(key));
        app_config->set<bool>(key, false);
        REQUIRE(app_config->save());
    }
    const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
    CHECK_FALSE(app_config->get<bool>(key));
}

TEST_CASE(
    "Don't show again of the import offer of 2.x presets changes no other setting",
    "[AppConfig][Persistence][LegacyImportOffer]"
)
{
    const std::string key{"legacy_preset_import_offer_dismissed"};
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        // The welcome dialog is not finished yet.
        app_config->set<bool>("initialized", false);
        app_config->set<bool>("show_splash_screen", false);
        REQUIRE(app_config->save());
    }
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>(key, true);
        REQUIRE(app_config->save());
    }
    const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
    CHECK(app_config->get<bool>(key));
    // The welcome dialog shows again at the next start, and other settings are kept.
    CHECK_FALSE(app_config->get<bool>("initialized"));
    CHECK_FALSE(app_config->get<bool>("show_splash_screen"));
}

TEST_CASE("A settings file which cannot be read is not overwritten", "[AppConfig][Persistence]")
{
    TemporaryDataDir data_dir;
    // Not JSON, as the file of a 2.6 report which contained null characters.
    const std::string unreadable =
        std::string("{\"app_config_settings\": {\"theme\": \"light\"") + '\0' + '\0';
    write_file(data_dir.settings_file(), unreadable);

    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("show_splash_screen", false);
        app_config->save();
    }
    CHECK(any_file_has_content(data_dir.settings_dir(), unreadable));
}

TEST_CASE(
    "A settings file without its advanced part keeps the settings",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name] = {{"show_splash_screen", false}, {"initialized", true}};
    write_file(data_dir.settings_file(), json.dump(2));

    const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
    CHECK_FALSE(app_config->get<bool>("show_splash_screen"));
    CHECK(app_config->get<bool>("initialized"));
}

TEST_CASE(
    "A setting with an unreadable value does not reset the others",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name]           = {{"theme", "no-such-theme"}, {"show_splash_screen", false}};
    json["app_settings_advanced"] = {
        {"printer_favorite_presets", {"printer-a"}},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()}
    };
    const std::string original = json.dump(2);
    write_file(data_dir.settings_file(), original);

    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        CHECK_FALSE(app_config->get<bool>("show_splash_screen"));
        CHECK(app_config->app_settings_advanced().printer_favorite_presets.contains("printer-a"));
        app_config->set<bool>("restore_win_position", false);
        app_config->save();
    }
    // The value which could not be read stays available to the user.
    CHECK(any_file_has_content(data_dir.settings_dir(), original));
}

TEST_CASE(
    "A settings section which is not an object does not lose the file",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    const std::string original = "{\"app_config_settings\": [1, 2, 3]}";
    write_file(data_dir.settings_file(), original);
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->save();
    }
    CHECK(any_file_has_content(data_dir.settings_dir(), original));
}

TEST_CASE("Settings of another version are kept", "[AppConfig][Persistence]")
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name] = {{"show_splash_screen", false}, {"setting_of_a_newer_version", {1, 2}}};
    write_file(data_dir.settings_file(), json.dump(2));
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("restore_win_position", false);
        REQUIRE(app_config->save());
    }
    const nlohmann::ordered_json saved =
        nlohmann::ordered_json::parse(read_file(data_dir.settings_file()));
    REQUIRE(saved[settings_name].contains("setting_of_a_newer_version"));
    CHECK(saved[settings_name]["setting_of_a_newer_version"] == nlohmann::ordered_json({1, 2}));
}

TEST_CASE(
    "An instance which changed nothing does not overwrite the settings at exit",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config();
        REQUIRE(first_start->save());
    }

    std::unique_ptr<AppConfig> idle_instance = AppConfig::create_app_config();
    {
        std::unique_ptr<AppConfig> instance = AppConfig::create_app_config();
        instance->set<bool>("show_splash_screen", false);
        REQUIRE(instance->save());
    }
    idle_instance.reset();

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config();
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
}

TEST_CASE(
    "Destroying the settings does not save them, their owner saves them before",
    "[AppConfig][Persistence]"
)
{
    // The settings of the application belong to a static object. Saving them from its destructor
    // runs during static destruction, when the definitions serialize() reads may be destroyed.
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config();
        REQUIRE(first_start->save());
    }
    const std::string saved = read_file(data_dir.settings_file());
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("show_splash_screen", false);
    }
    CHECK(read_file(data_dir.settings_file()) == saved);
}

TEST_CASE("Two instances keep each other's changes", "[AppConfig][Persistence]")
{
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> first_start = AppConfig::create_app_config();
        REQUIRE(first_start->save());
    }

    std::unique_ptr<AppConfig> first  = AppConfig::create_app_config();
    std::unique_ptr<AppConfig> second = AppConfig::create_app_config();
    first->set<bool>("show_splash_screen", false);
    REQUIRE(first->save());
    // The second instance still has the old value of show_splash_screen in memory.
    second->set<bool>("restore_win_position", false);
    REQUIRE(second->save());
    // And keeps it in memory: its later saves do not put it back either.
    second->set<bool>("show_estimated_times_in_dbl_slider", false);
    REQUIRE(second->save());
    REQUIRE(second->save());
    first.reset();
    second.reset();

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config();
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
    CHECK_FALSE(restarted->get<bool>("restore_win_position"));
    CHECK_FALSE(restarted->get<bool>("show_estimated_times_in_dbl_slider"));
}

TEST_CASE(
    "Two instances started from the backup keep each other's changes",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("initialized", true);
        REQUIRE(app_config->save());
    }
    // Only the backup is left.
    fs::remove(data_dir.settings_file());

    std::unique_ptr<AppConfig> first  = AppConfig::create_app_config();
    std::unique_ptr<AppConfig> second = AppConfig::create_app_config();
    first->set<bool>("show_splash_screen", false);
    REQUIRE(first->save());
    second->set<bool>("restore_win_position", false);
    REQUIRE(second->save());
    first.reset();
    second.reset();

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config();
    CHECK(restarted->get<bool>("initialized"));
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
    CHECK_FALSE(restarted->get<bool>("restore_win_position"));
}

TEST_CASE("Sections and members of another version are kept", "[AppConfig][Persistence]")
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name] = {{"show_splash_screen", false}};
    json["app_settings_advanced"] =
        {{"printer_favorite_presets", {"printer-a"}}, {"member_of_a_newer_version", "value"}};
    json["section_of_a_newer_version"] = {{"key", 1}};
    write_file(data_dir.settings_file(), json.dump(2));
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("restore_win_position", false);
        REQUIRE(app_config->save());
    }
    const nlohmann::ordered_json saved =
        nlohmann::ordered_json::parse(read_file(data_dir.settings_file()));
    CHECK(saved["section_of_a_newer_version"] == json["section_of_a_newer_version"]);
    CHECK(saved["app_settings_advanced"]["member_of_a_newer_version"] == "value");
}

TEST_CASE(
    "Printer favorites of a version without their configurations are kept as they are",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name]           = {{"show_splash_screen", false}};
    json["app_settings_advanced"] = {{"printer_favorite_presets", {"printer-a"}}};
    write_file(data_dir.settings_file(), json.dump(2));
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        CHECK(app_config->app_settings_advanced().printer_favorite_config_id("printer-a").empty());
        app_config->app_settings_advanced()
            .toggle_printer_favorite_preset("printer-b", "config-b", {});
        REQUIRE(app_config->save());
    }
    const nlohmann::ordered_json saved =
        nlohmann::ordered_json::parse(read_file(data_dir.settings_file()));
    const nlohmann::ordered_json& advanced = saved["app_settings_advanced"];
    CHECK(
        advanced["printer_favorite_presets"] == nlohmann::ordered_json({"printer-a", "printer-b"})
    );
    CHECK(
        advanced["printer_favorite_config_ids"] == nlohmann::ordered_json{{"printer-b", "config-b"}}
    );

    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config();
    CHECK(restarted->app_settings_advanced().printer_favorite_config_id("printer-a").empty());
    CHECK(restarted->app_settings_advanced().printer_favorite_config_id("printer-b") == "config-b");
}

TEST_CASE(
    "Printer favorites are kept per printer configuration across a restart",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name] = {{"show_splash_screen", false}};
    // Written by a version before the favorites per printer configuration.
    json["app_settings_advanced"] = {
        {"printer_favorite_presets", {"COREONE_INDX", "XL"}},
        {"printer_favorite_config_ids", {{"COREONE_INDX", "c1indx-8t"}}}
    };
    write_file(data_dir.settings_file(), json.dump(2));
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        AppSettingsAdvanced& advanced         = app_config->app_settings_advanced();
        CHECK(advanced.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
        CHECK(advanced.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
        // No longer a favorite in 4T, as the star of its row is clicked.
        advanced.toggle_printer_favorite_preset(
            "COREONE_INDX",
            "c1indx-4t",
            {"c1indx-4t", "c1indx-8t"}
        );
        REQUIRE(app_config->save());
    }
    const nlohmann::ordered_json saved =
        nlohmann::ordered_json::parse(read_file(data_dir.settings_file()));
    const nlohmann::ordered_json& advanced = saved["app_settings_advanced"];
    // An older version still reads both favorites, and the printer configuration of the first.
    CHECK(advanced["printer_favorite_presets"] == nlohmann::ordered_json({"COREONE_INDX", "XL"}));
    CHECK(
        advanced["printer_favorite_config_ids"]
        == nlohmann::ordered_json{{"COREONE_INDX", "c1indx-8t"}}
    );
    CHECK(
        advanced["printer_favorite_configs"]
        == nlohmann::ordered_json{{"COREONE_INDX", nlohmann::ordered_json::array({"c1indx-8t"})}}
    );

    const std::unique_ptr<AppConfig> restarted    = AppConfig::create_app_config();
    const AppSettingsAdvanced& restarted_advanced = restarted->app_settings_advanced();
    CHECK_FALSE(restarted_advanced.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    CHECK(restarted_advanced.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK(restarted_advanced.contains_printer_favorite_preset("XL", "xl-5t"));
}

TEST_CASE(
    "An advanced setting which cannot be read does not reset the others",
    "[AppConfig][Persistence]"
)
{
    TemporaryDataDir data_dir;
    nlohmann::ordered_json json;
    json[settings_name] = {{"show_splash_screen", false}};
    // No material favorites (a file of another version), and one dialog position not readable.
    json["app_settings_advanced"] = {
        {"printer_favorite_presets", {"printer-a"}},
        {"recent_projects", nlohmann::ordered_json::array()},
        {"pinned_dialogs",
         {{"Broken", {{"left", "not a number"}}},
          {"Dialog", {{"left", 1.0}, {"top", 2.0}, {"width", 3.0}, {"height", 4.0}}}}}
    };
    write_file(data_dir.settings_file(), json.dump(2));

    const std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
    const AppSettingsAdvanced& advanced         = app_config->app_settings_advanced();
    CHECK(advanced.printer_favorite_presets.contains("printer-a"));
    CHECK(advanced.dialog_geometry("Dialog").has_value());
}

TEST_CASE("Settings restored from the backup stay after a restart", "[AppConfig][Persistence]")
{
    TemporaryDataDir data_dir;
    {
        std::unique_ptr<AppConfig> app_config = AppConfig::create_app_config();
        app_config->set<bool>("show_splash_screen", false);
        REQUIRE(app_config->save());
    }
    write_file(data_dir.settings_file(), "");
    {
        std::unique_ptr<AppConfig> restored = AppConfig::create_app_config();
        CHECK_FALSE(restored->get<bool>("show_splash_screen"));
        restored->set<bool>("restore_win_position", false);
        REQUIRE(restored->save());
    }
    const std::unique_ptr<AppConfig> restarted = AppConfig::create_app_config();
    CHECK_FALSE(restarted->get<bool>("show_splash_screen"));
    CHECK_FALSE(restarted->get<bool>("restore_win_position"));
}
