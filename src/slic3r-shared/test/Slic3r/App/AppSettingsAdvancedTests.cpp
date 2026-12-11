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
    settings.toggle_printer_favorite_preset("printer-a", "config-a");
    settings.toggle_printer_favorite_preset("printer-b", "");
    REQUIRE(settings.contains_printer_favorite_preset("printer-a", "config-a"));
    REQUIRE(settings.contains_printer_favorite_preset("printer-b", ""));
    CHECK(settings.printer_favorite_config_id("printer-a") == "config-a");
    CHECK(settings.printer_favorite_config_id("printer-b").empty());

    const nlohmann::ordered_json json_value = settings;
    const AppSettingsAdvanced loaded        = json_value.get<AppSettingsAdvanced>();
    CHECK(loaded.printer_favorite_presets == settings.printer_favorite_presets);
    CHECK(loaded.printer_favorite_config_id("printer-a") == "config-a");

    // No longer a favorite: its printer configuration is forgotten too.
    settings.toggle_printer_favorite_preset("printer-a", "config-a");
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
    loaded.toggle_printer_favorite_preset("new", "config-new");
    const nlohmann::ordered_json saved = loaded;
    CHECK(saved["printer_favorite_presets"] == nlohmann::ordered_json::array({"new", "old"}));
    CHECK(saved["printer_favorite_config_ids"] == nlohmann::ordered_json{{"new", "config-new"}});
}

TEST_CASE("AppSettingsAdvanced: the welcome wizard stores its printers with their configurations")
{
    AppSettingsAdvanced settings;
    settings.toggle_printer_favorite_preset("before", "config-before");
    // What WelcomeDialog::finalize() does with the printers it adds.
    settings.clear_printer_favorite_presets();
    settings.toggle_printer_favorite_preset("xl", "config-xl-5t");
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
