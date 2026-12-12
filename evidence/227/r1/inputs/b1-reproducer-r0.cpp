// The reproducer of review round 1 on r0: the configurations as the star of r0
// (LogicalPrinterSettingsButton) collected them, from printer_presets().
TEST_CASE(
    "A printer favorite of an older version unstarred in one configuration stays in the others",
    "[PresetStatePersistence][FavoritePrinterConfig]"
)
{
    DataFolder folder;
    Run run{folder.paths};
    const std::string indx_4t = run.config_id_of_template("c1indx-4t");
    REQUIRE(!indx_4t.empty());
    const std::string indx_8t = select_config_of_template(run, "c1indx-8t");
    const std::string indx    = run.presets().selected_preset_ids().printer_id;

    std::vector<std::string> config_ids;
    const PresetItemObservableList& printer_presets = run.presets().printer_presets();
    for (size_t index = 0; index < printer_presets.items().size(); ++index) {
        const PresetItem& item = printer_presets.items().at(index);
        if (item.id == indx) {
            config_ids.push_back(item.hw_printer_config_id);
        }
    }
    CHECK(std::ranges::find(config_ids, indx_4t) != config_ids.end());
    CHECK(std::ranges::find(config_ids, indx_8t) != config_ids.end());

    Slic3r::App::AppSettingsAdvanced settings;
    settings.printer_favorite_presets = {indx};
    settings.toggle_printer_favorite_preset(indx, indx_8t, config_ids);
    CHECK_FALSE(settings.contains_printer_favorite_preset(indx, indx_8t));
    CHECK(settings.contains_printer_favorite_preset(indx, indx_4t));
}
