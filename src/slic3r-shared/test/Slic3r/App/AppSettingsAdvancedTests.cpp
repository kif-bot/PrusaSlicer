#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/AppSettingsAdvanced.hpp>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace Slic3r::App;

TEST_CASE("AppSettingsAdvanced: pinned dialogs JSON round trip")
{
    AppSettingsAdvanced settings;
    const Yoga::DialogGeometry geometry{10.f, 20.f, 300.f, 400.f, true};
    settings.set_dialog_geometry("TestDialog", geometry);

    const nlohmann::ordered_json json_value = settings;
    const AppSettingsAdvanced loaded        = json_value.get<AppSettingsAdvanced>();

    REQUIRE(loaded.dialog_geometry("TestDialog") == geometry);
    REQUIRE_FALSE(loaded.dialog_geometry("Other").has_value());
}

TEST_CASE("AppSettingsAdvanced: JSON without pinned dialogs still loads")
{
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array()},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()}
    };

    AppSettingsAdvanced loaded;
    REQUIRE_NOTHROW(loaded = json_value.get<AppSettingsAdvanced>());
    REQUIRE(loaded.pinned_dialogs.empty());
}

TEST_CASE("AppSettingsAdvanced: invalid pinned dialogs are dropped")
{
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array({"printer"})},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()},
        {"pinned_dialogs", {{"TestDialog", {{"left", nullptr}}}}}
    };

    AppSettingsAdvanced loaded;
    REQUIRE_NOTHROW(loaded = json_value.get<AppSettingsAdvanced>());
    REQUIRE(loaded.pinned_dialogs.empty());
    REQUIRE(loaded.printer_favorite_presets.contains("printer"));
}

TEST_CASE("AppSettingsAdvanced: a printer favorite keeps the printer configuration it was made in")
{
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("printer-a", "config-a", {});
    settings.toggle_printer_favorite_preset("printer-b", "", {});
    REQUIRE(settings.contains_printer_favorite_preset("printer-a", "config-a"));
    REQUIRE(settings.contains_printer_favorite_preset("printer-b", ""));
    CHECK(settings.printer_favorite_config_id("printer-a") == "config-a");
    CHECK(settings.printer_favorite_config_id("printer-b").empty());

    const nlohmann::ordered_json json_value = settings;
    const AppSettingsAdvanced loaded        = json_value.get<AppSettingsAdvanced>();
    CHECK(loaded.printer_favorite_presets == settings.printer_favorite_presets);
    CHECK(loaded.printer_favorite_config_id("printer-a") == "config-a");

    // No longer a favorite: its printer configuration is forgotten too.
    settings.toggle_printer_favorite_preset("printer-a", "config-a", {});
    CHECK_FALSE(settings.contains_printer_favorite_preset("printer-a", "config-a"));
    CHECK(settings.printer_favorite_config_id("printer-a").empty());
    CHECK(settings.printer_favorite_config_ids.empty());
}

TEST_CASE("AppSettingsAdvanced: printer favorites of a version without their configurations")
{
    // As a version before the printer configurations of the favorites writes them.
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array({"old"})},
        {"material_favorite_presets", nlohmann::ordered_json::array()},
        {"recent_projects", nlohmann::ordered_json::array()}
    };
    AppSettingsAdvanced loaded;
    REQUIRE(load_app_settings_advanced(json_value, loaded).empty());
    REQUIRE(loaded.printer_favorite_presets == AppSettingsAdvanced::PrinterFavoritePresets{"old"});
    CHECK(loaded.printer_favorite_config_id("old").empty());

    // Another favorite does not change it.
    loaded.toggle_printer_favorite_preset("new", "config-new", {});
    const nlohmann::ordered_json saved = loaded;
    CHECK(saved["printer_favorite_presets"] == nlohmann::ordered_json::array({"new", "old"}));
    CHECK(saved["printer_favorite_config_ids"] == nlohmann::ordered_json{{"new", "config-new"}});
}

TEST_CASE("AppSettingsAdvanced: the welcome wizard stores its printers with their configurations")
{
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("before", "config-before", {});
    // What WelcomeDialog::finalize() does with the printers it adds.
    settings.clear_printer_favorite_presets();
    settings.toggle_printer_favorite_preset("xl", "config-xl-5t", {});
    CHECK(settings.printer_favorite_presets == AppSettingsAdvanced::PrinterFavoritePresets{"xl"});
    CHECK(
        settings.printer_favorite_config_ids
        == AppSettingsAdvanced::PrinterFavoriteConfigIds{{"xl", "config-xl-5t"}}
    );
}

TEST_CASE("AppSettingsAdvanced: unreadable printer configurations of the favorites")
{
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array({"printer"})},
        {"printer_favorite_config_ids", nlohmann::ordered_json::array({"not an object"})}
    };
    AppSettingsAdvanced loaded;
    CHECK(
        load_app_settings_advanced(json_value, loaded)
        == std::vector<std::string>{"printer_favorite_config_ids"}
    );
    CHECK(loaded.printer_favorite_presets.contains("printer"));
    CHECK(loaded.printer_favorite_config_ids.empty());
}

namespace {

/** @brief The printer configurations of one printer preset, as in the bundle of Prusa Research. */
const std::vector<std::string> indx_configs{"c1indx-4t", "c1indx-8t"};

} // namespace

TEST_CASE("AppSettingsAdvanced: a printer favorite is one of its printer configurations")
{
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-8t", indx_configs);
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK_FALSE(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    // In some printer configuration.
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", ""));

    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-4t", indx_configs);
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    CHECK(settings.printer_favorite_config_id("COREONE_INDX") == "c1indx-4t");

    // No longer a favorite in one of them: still in the other one.
    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-4t", indx_configs);
    CHECK_FALSE(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK(settings.printer_favorite_presets.contains("COREONE_INDX"));
    CHECK(settings.printer_favorite_config_id("COREONE_INDX") == "c1indx-8t");

    // In none of them: no longer a favorite printer preset.
    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-8t", indx_configs);
    CHECK_FALSE(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK(settings.printer_favorite_presets.empty());
    CHECK(settings.printer_favorite_config_ids.empty());
    CHECK(settings.printer_favorite_configs.empty());
}

TEST_CASE(
    "AppSettingsAdvanced: a printer favorite of an older version is one in all configurations"
)
{
    // As a version before the favorites per printer configuration writes them; with the printer
    // configuration it was made a favorite in, or without one.
    const nlohmann::ordered_json json_value = {
        {"printer_favorite_presets", nlohmann::ordered_json::array({"COREONE_INDX", "XL"})},
        {"printer_favorite_config_ids", {{"COREONE_INDX", "c1indx-8t"}}}
    };
    AppSettingsAdvanced loaded;
    REQUIRE(load_app_settings_advanced(json_value, loaded).empty());
    CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK(loaded.contains_printer_favorite_preset("XL", "xl-2t"));
    CHECK(loaded.contains_printer_favorite_preset("XL", "xl-5t"));

    SECTION("No longer a favorite in one printer configuration: still one in the others")
    {
        loaded.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-8t", indx_configs);
        CHECK_FALSE(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
        CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
        // The printer configuration it was made a favorite in is one it is still a favorite in.
        CHECK(loaded.printer_favorite_config_id("COREONE_INDX") == "c1indx-4t");
        // Other favorites stay as they were.
        CHECK(loaded.contains_printer_favorite_preset("XL", "xl-2t"));
        CHECK(loaded.contains_printer_favorite_preset("XL", "xl-5t"));

        loaded.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-4t", indx_configs);
        CHECK_FALSE(loaded.printer_favorite_presets.contains("COREONE_INDX"));
    }
    SECTION("The only printer configuration of its printer preset")
    {
        loaded.toggle_printer_favorite_preset("XL", "xl-5t", {"xl-5t"});
        CHECK_FALSE(loaded.contains_printer_favorite_preset("XL", "xl-5t"));
        CHECK(
            loaded.printer_favorite_presets
            == AppSettingsAdvanced::PrinterFavoritePresets{"COREONE_INDX"}
        );
    }
}

TEST_CASE("AppSettingsAdvanced: printer favorites per printer configuration JSON round trip")
{
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-8t", indx_configs);
    settings.toggle_printer_favorite_preset("old", "", {});

    const nlohmann::ordered_json saved = settings;
    // What versions before the favorites per printer configuration read.
    CHECK(
        saved["printer_favorite_presets"] == nlohmann::ordered_json::array({"COREONE_INDX", "old"})
    );
    CHECK(
        saved["printer_favorite_config_ids"]
        == nlohmann::ordered_json{{"COREONE_INDX", "c1indx-8t"}}
    );
    CHECK(
        saved["printer_favorite_configs"]
        == nlohmann::ordered_json{{"COREONE_INDX", nlohmann::ordered_json::array({"c1indx-8t"})}}
    );

    AppSettingsAdvanced loaded;
    REQUIRE(load_app_settings_advanced(saved, loaded).empty());
    CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK_FALSE(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    CHECK(loaded.contains_printer_favorite_preset("old", "any"));
}

TEST_CASE("AppSettingsAdvanced: printer favorites an older version changed since")
{
    // This version made COREONE_INDX a favorite in 8T only.
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-8t", indx_configs);
    nlohmann::ordered_json json_value = settings;

    SECTION("Removed by the older version")
    {
        json_value["printer_favorite_presets"]    = nlohmann::ordered_json::array();
        json_value["printer_favorite_config_ids"] = nlohmann::ordered_json::object();
        AppSettingsAdvanced loaded;
        REQUIRE(load_app_settings_advanced(json_value, loaded).empty());
        CHECK_FALSE(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
        CHECK(loaded.printer_favorite_configs.empty());
    }
    SECTION("Made a favorite again in another printer configuration by the older version")
    {
        // The older version showed it as a favorite in all printer configurations.
        json_value["printer_favorite_config_ids"] = {{"COREONE_INDX", "c1indx-4t"}};
        AppSettingsAdvanced loaded;
        REQUIRE(load_app_settings_advanced(json_value, loaded).empty());
        CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
        CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    }
    SECTION("Unreadable printer configurations of the favorites lose no favorite")
    {
        json_value["printer_favorite_configs"] = nlohmann::ordered_json::array({"not an object"});
        AppSettingsAdvanced loaded;
        CHECK(
            load_app_settings_advanced(json_value, loaded)
            == std::vector<std::string>{"printer_favorite_configs"}
        );
        CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
        CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    }
}

TEST_CASE("AppSettingsAdvanced: the welcome wizard makes a printer a favorite in its configuration")
{
    AppSettingsAdvanced settings;
    // What WelcomeDialog::finalize() does with the printers it adds.
    settings.clear_printer_favorite_presets();
    settings.add_printer_favorite_preset("COREONE_INDX", "c1indx-8t");
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK_FALSE(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));

    // The same printer twice stays a favorite.
    settings.add_printer_favorite_preset("COREONE_INDX", "c1indx-8t");
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK(settings.printer_favorite_config_id("COREONE_INDX") == "c1indx-8t");

    // Another printer configuration of the same printer preset.
    settings.add_printer_favorite_preset("COREONE_INDX", "c1indx-4t");
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
    CHECK(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK(
        settings.printer_favorite_configs
        == AppSettingsAdvanced::PrinterFavoriteConfigs{{"COREONE_INDX", {"c1indx-4t", "c1indx-8t"}}}
    );

    // Without a printer configuration: in all of them, but not over a favorite there is.
    settings.add_printer_favorite_preset("COREONE_INDX", "");
    CHECK_FALSE(settings.contains_printer_favorite_preset("COREONE_INDX", "c1indx-other"));
    settings.add_printer_favorite_preset("XL", "");
    CHECK(settings.contains_printer_favorite_preset("XL", "xl-5t"));
    settings.add_printer_favorite_preset("XL", "");
    CHECK(settings.contains_printer_favorite_preset("XL", "xl-5t"));
}

TEST_CASE("AppSettingsAdvanced: a change by an older version which the printer favorites miss")
{
    // This version made COREONE_INDX a favorite in 8T only. An older version removed it, then
    // made it a favorite again in 8T: it shows it in all printer configurations, but the
    // printer configurations stored by this version agree with what that version wrote, so they
    // are kept. A known limit, see drop_printer_favorite_configs_of_older_versions().
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("COREONE_INDX", "c1indx-8t", indx_configs);
    const nlohmann::ordered_json json_value = settings;

    AppSettingsAdvanced loaded;
    REQUIRE(load_app_settings_advanced(json_value, loaded).empty());
    CHECK(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-8t"));
    CHECK_FALSE(loaded.contains_printer_favorite_preset("COREONE_INDX", "c1indx-4t"));
}

TEST_CASE("AppSettingsAdvanced: a favorite material variant of an earlier version becomes its root")
{
    AppSettingsAdvanced settings;
    settings.material_favorite_presets = {"variant-hf", "variant-std", "root-b", "unknown"};
    settings.use_root_ids_for_material_favorites({
        {"variant-hf", "root-a"},
        {"variant-std", "root-a"},
        {"variant-b", "root-b"},
    });
    CHECK(
        settings.material_favorite_presets
        == AppSettingsAdvanced::MaterialFavoritePresets{"root-a", "root-b", "unknown"}
    );

    SECTION("a star removed with the root id is gone for every variant")
    {
        settings.toggle_material_favorite_preset("root-a");
        CHECK_FALSE(settings.contains_material_favorite_preset("root-a"));
    }
}
