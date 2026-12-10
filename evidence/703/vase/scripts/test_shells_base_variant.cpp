// Appended to tests/fff_print/test_shells.cpp of the head commit, cut before the test
// "Spiral vase rejects a print mode that prints what the spiral cannot", for the run on master.

// Base variant of "Spiral vase rejects a print mode that prints what the spiral cannot" (the head
// test names the error codes the head adds): any error is expected.
TEST_CASE("Base: spiral vase rejects a print mode that prints what the spiral cannot", "[Shells][SpiralVase]")
{
    TestConfig config{vase_conflict_config()};
    Domain::MacroOverridesLayerFDM& plugin_layer{config.macro_overrides["org.example.print_mode"]};
    plugin_layer.slot_overrides.resize(1);
    SECTION("spiral vase only, with the print values")
    {
        plugin_layer.overrides.overrides.set("spiral_vase", true);
        CHECK_FALSE(update_errors(config).empty());
    }
    SECTION("over the vase mode layer")
    {
        config.macro_overrides[Domain::vase_mode_layer_id()] = Domain::make_vase_mode_layer(1);
        plugin_layer.slot_overrides.front().overrides.set("perimeters", 2);
        plugin_layer.overrides.overrides.set("support_material", SupportMode::Everywhere);
        CHECK_FALSE(update_errors(config).empty());
    }
}
