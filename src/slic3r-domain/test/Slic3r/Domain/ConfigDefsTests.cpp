#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigDefsSLA.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace Slic3r::Domain;

namespace {

// Locations of the per-object (and per-volume) settings.
bool is_object_location(const ConfigLocation& location)
{
    if (const auto* fdm = std::get_if<FDMConfigLocation>(&location)) {
        return *fdm == FDMConfigLocation::Object || *fdm == FDMConfigLocation::Volume;
    }
    if (const auto* sla = std::get_if<SLAConfigLocation>(&location)) {
        return *sla == SLAConfigLocation::Object;
    }
    return false;
}

void check_object_override_option_groups(const ConfigDefinitions& defs)
{
    std::size_t checked{0};
    for (const ConfigItemDef& def : defs.defs()) {
        // OverrideSettingsDialog does not show the extruder category.
        if (def.category == ConfigItemDef::Category::Hidden
            || def.category == ConfigItemDef::Category::Object_Extruders
            || !std::ranges::any_of(def.overrides_in, is_object_location))
        {
            continue;
        }
        INFO(def.name);
        // OverrideSettingsDialog groups the options of a category by their option group and
        // panics on an unknown one.
        CHECK(def.option_group != ConfigItemDef::OptionGroup::Unknown);
        ++checked;
    }
    CHECK(checked > 0);
}

} // namespace

TEST_CASE("Every per-object override has an option group", "[ConfigDefs]")
{
    SECTION("FFF") { check_object_override_option_groups(get_defs_fdm()); }
    SECTION("SLA") { check_object_override_option_groups(get_defs_sla()); }
}

TEST_CASE("Material preset colors are hidden", "[ConfigDefs]")
{
    // The color is set at the project level, the preset color is only its fallback.
    const auto check_hidden = [](const ConfigDefinitions& defs, const std::string& name) {
        INFO(name);
        const auto it{std::ranges::find(defs.defs(), name, &ConfigItemDef::name)};
        REQUIRE(it != defs.defs().end());
        CHECK(it->category == ConfigItemDef::Category::Hidden);
    };
    SECTION("FFF") { check_hidden(get_defs_fdm(), "filament_colour"); }
    SECTION("SLA") { check_hidden(get_defs_sla(), "material_colour"); }
}

TEST_CASE("SLA output precision tooltip states the unit of the value", "[ConfigDefs]")
{
    // The value is a length in millimeters, the tooltip used to say nanometers.
    const ConfigDefinitions& defs{get_defs_sla()};
    const auto it{std::ranges::find(defs.defs(), "sla_output_precision", &ConfigItemDef::name)};
    REQUIRE(it != defs.defs().end());
    REQUIRE(it->units.size() == 1);
    CHECK(it->units.front() == "mm");
    INFO(it->tooltip);
    CHECK(it->tooltip.find("in millimeters") != std::string::npos);
    CHECK(it->tooltip.find("nanomet") == std::string::npos);
}

TEST_CASE("A value is in the range of its definition", "[ConfigDefs]")
{
    ConfigItemDef def;
    def.min = 0.;
    def.max = 2.;

    CHECK(is_in_range(def, ConfigValue{1.}));
    CHECK(is_in_range(def, ConfigValue{0.}));
    CHECK(is_in_range(def, ConfigValue{2.}));
    CHECK_FALSE(is_in_range(def, ConfigValue{-0.5}));
    CHECK_FALSE(is_in_range(def, ConfigValue{2.5}));
    CHECK_FALSE(is_in_range(def, ConfigValue{std::numeric_limits<double>::quiet_NaN()}));
    CHECK_FALSE(is_in_range(def, ConfigValue{-1}));
    CHECK(is_in_range(def, ConfigValue{std::optional<int>{}}));
    CHECK_FALSE(is_in_range(def, ConfigValue{std::optional<int>{3}}));
    CHECK(is_in_range(def, ConfigValue{std::vector<double>{0., 1., 2.}}));
    CHECK_FALSE(is_in_range(def, ConfigValue{std::vector<double>{1., 3.}}));
    CHECK_FALSE(is_in_range(def, ConfigValue{std::vector<int>{1, -1}}));
    CHECK_FALSE(is_in_range(def, ConfigValue{Percentage{5.}}));
    CHECK_FALSE(is_in_range(def, ConfigValue{FloatOrPercentage{Percentage{5.}}}));
    CHECK(is_in_range(def, ConfigValue{FloatOrPercentage{1.5}}));
    // Values that are not numbers are in any range.
    CHECK(is_in_range(def, ConfigValue{std::string{"-5"}}));
    CHECK(is_in_range(def, ConfigValue{true}));

    SECTION("Only a minimum")
    {
        def.max.reset();
        CHECK(is_in_range(def, ConfigValue{1e9}));
        CHECK_FALSE(is_in_range(def, ConfigValue{-1e-9}));
    }
    SECTION("No limits")
    {
        def.min.reset();
        def.max.reset();
        CHECK(is_in_range(def, ConfigValue{-1e9}));
    }
}
