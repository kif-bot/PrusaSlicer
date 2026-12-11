#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Expr/Eval.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Domain/ConfigBoxesFDM.hpp"

#include <boost/variant/get.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

using Slic3r::Biz::Expr::ValueMap;

bool holds(const std::string& condition, const ValueMap& values)
{
    const auto result =
        Slic3r::Biz::Expr::Eval{}.eval(Slic3r::Biz::Expr::Parser{}.parse(condition), values);
    return boost::get<bool>(result);
}

ValueMap merged(ValueMap values, const ValueMap& other)
{
    for (const auto& [name, value] : other)
        values[name] = value;
    return values;
}

} // namespace

// Fork issue #459: a saved preset keeps the conditions on the hardware, and applies to the values of
// the other presets as they are saved.
TEST_CASE(
    "The condition of a saved preset applies to the saved values of other presets",
    "[PresetSaver]"
)
{
    using Slic3r::Biz::Preset::IO::OtherPresetValues;
    using Slic3r::Biz::Preset::IO::Details::condition_for_saving;

    // The hardware the preset was evaluated for, and another one.
    const ValueMap hardware{
        {"printer.model", std::string{"XL"}},
        {"tool.nozzle_diameter", 0.4},
        {"tool.nozzle_high_flow", false},
    };
    const ValueMap other_hardware{
        {"printer.model", std::string{"XL"}},
        {"tool.nozzle_diameter", 0.6},
        {"tool.nozzle_high_flow", false},
    };
    // Values of the print preset and the printer preset: as evaluated, and as saved.
    const ValueMap evaluated{
        {"print.layer_height", 0.15},
        {"print.quality", std::string{"speed"}},
        {"printer.input_shaper", true},
    };
    const ValueMap saved{
        {"print.layer_height", 0.123456789},
        {"print.quality", std::string{"detail \"fine\""}},
        {"printer.input_shaper", false},
    };
    const OtherPresetValues other_values{.evaluated = evaluated, .saved = saved};

    struct Case
    {
        const char* description;
        std::vector<std::string> conditions;
        // The condition has to be the same as before for these values, e.g. for presets which
        // refer to no other preset.
        bool unchanged;
    };

    const std::vector<Case> cases{
        {"hardware only", {"printer.model == \"XL\"", "tool.nozzle_diameter == 0.4"}, true},
        {"hardware, negated variants",
         {"!(tool.nozzle_diameter == 0.25)", "!tool.nozzle_high_flow"},
         true},
        {"layer height",
         {"printer.model == \"XL\"", "tool.nozzle_diameter == 0.4", "print.layer_height == 0.15"},
         false},
        {"layer height, negated earlier variants",
         {"tool.nozzle_diameter == 0.4",
          "print.layer_height == 0.15",
          "!(print.layer_height == 0.1)",
          "!(print.layer_height == 0.07)"},
         false},
        {"layer height range",
         {"tool.nozzle_diameter == 0.4", "print.layer_height >= 0.1 && print.layer_height < 0.2"},
         false},
        {"other print value", {"tool.nozzle_diameter == 0.4", "print.quality == \"speed\""}, false},
        {"other print value, regular expression",
         {"tool.nozzle_diameter == 0.4", "print.quality =~ /sp.*/"},
         false},
        {"printer preset value", {"tool.nozzle_diameter == 0.4", "printer.input_shaper"}, false},
        {"hardware and print value in one condition",
         {"tool.nozzle_diameter == 0.4 && print.layer_height == 0.15"},
         false},
        // E.g. a preset of a project, evaluated in another session with other values.
        {"layer height the preset was not evaluated with",
         {"tool.nozzle_diameter == 0.4", "print.layer_height == 0.2"},
         false},
        {"hardware or print value in one condition",
         {"tool.nozzle_diameter == 0.4 || print.layer_height < 0.1"},
         false},
    };

    for (const auto& c : cases) {
        INFO(c.description);
        const std::string condition =
            Slic3r::Domain::Expr::to_string(condition_for_saving(c.conditions, other_values));
        INFO(condition);
        // The saved condition is stored as text and parsed again.
        const ValueMap saved_values = merged(hardware, saved);
        CHECK(holds(condition, saved_values));
        // The hardware conditions are kept.
        bool other_hardware_matched = true;
        for (const auto& original : c.conditions)
            other_hardware_matched =
                other_hardware_matched && holds(original, merged(other_hardware, evaluated));
        CHECK(holds(condition, merged(other_hardware, saved)) == other_hardware_matched);
        if (c.unchanged) {
            CHECK(holds(condition, merged(hardware, evaluated)));
        } else {
            // The preset applies to the saved values only, not to the evaluated ones.
            CHECK_FALSE(holds(condition, merged(hardware, evaluated)));
            for (const auto& [name, value] : saved) {
                if (condition.find(name) == std::string::npos)
                    continue;
                INFO(name);
                ValueMap changed = saved_values;
                changed[name]    = evaluated.at(name);
                CHECK_FALSE(holds(condition, changed));
            }
        }
    }
}

TEST_CASE("The condition of a saved preset keeps the values it does not depend on", "[PresetSaver]")
{
    using Slic3r::Biz::Preset::IO::Details::condition_for_saving;
    // Without values of other presets (e.g. for a printer preset) only the hardware conditions are
    // stored, as before.
    const auto condition = Slic3r::Domain::Expr::to_string(
        condition_for_saving({"printer.model == \"XL\"", "print.layer_height == 0.15"}, {})
    );
    CHECK(holds(condition, {{"printer.model", std::string{"XL"}}, {"print.layer_height", 0.15}}));
    CHECK_FALSE(
        holds(condition, {{"printer.model", std::string{"XL"}}, {"print.layer_height", 0.2}})
    );
}

namespace {

Slic3r::Domain::Preset::RootPresetNode
user_preset(std::optional<std::string> condition, std::vector<std::string> inherits = {"system-id"})
{
    Slic3r::Domain::Preset::PresetNode main;
    main.unconditional_inherits = std::move(inherits);
    if (condition.has_value()) {
        const auto expr = Slic3r::Biz::Expr::Parser{}.parse(*condition);
        main.condition =
            Slic3r::Domain::Preset::ParsedExpr{Slic3r::Domain::Preset::SourceLocatedExpr{expr}};
        main.condition->expr_str = Slic3r::Domain::Expr::to_string(expr);
    }
    Slic3r::Domain::Preset::RootPresetNode root;
    root.variants.push_back(main);
    return root;
}

std::optional<std::string> condition_of(const Slic3r::Domain::Preset::RootPresetNode& preset)
{
    const auto& condition = preset.variants.front().condition;
    if (!condition.has_value())
        return std::nullopt;
    // The printed condition is the stored one.
    CHECK(condition->expr_str == Slic3r::Domain::Expr::to_string(*condition->expr));
    return condition->expr_str;
}

} // namespace

// A user preset replaced by saving another one under its name still applies where it applied, so
// the presets saved with it stay usable.
TEST_CASE("A saved preset applies also where the replaced one applied", "[PresetSaver]")
{
    using Slic3r::Biz::Preset::IO::keep_applying_where_replaced;
    const ValueMap at_017{{"tool.nozzle_diameter", 0.4}, {"print.layer_height", 0.17}};
    const ValueMap at_013{{"tool.nozzle_diameter", 0.4}, {"print.layer_height", 0.13}};
    const ValueMap at_020{{"tool.nozzle_diameter", 0.4}, {"print.layer_height", 0.2}};
    const ValueMap other_nozzle{{"tool.nozzle_diameter", 0.6}, {"print.layer_height", 0.17}};

    SECTION("Both have conditions")
    {
        auto saved = user_preset("tool.nozzle_diameter == 0.4 && print.layer_height == 0.13");
        keep_applying_where_replaced(
            saved,
            user_preset("tool.nozzle_diameter == 0.4 && print.layer_height == 0.17")
        );
        const auto condition = condition_of(saved);
        REQUIRE(condition.has_value());
        CHECK(holds(*condition, at_013));
        CHECK(holds(*condition, at_017));
        CHECK_FALSE(holds(*condition, at_020));
        CHECK_FALSE(holds(*condition, other_nozzle));
    }
    SECTION("The replaced one applies everywhere")
    {
        auto saved = user_preset("print.layer_height == 0.13");
        keep_applying_where_replaced(saved, user_preset(std::nullopt));
        CHECK_FALSE(condition_of(saved).has_value());
    }
    SECTION("The saved one applies everywhere")
    {
        auto saved = user_preset(std::nullopt);
        keep_applying_where_replaced(saved, user_preset("print.layer_height == 0.17"));
        CHECK_FALSE(condition_of(saved).has_value());
    }
    SECTION("They inherit from different presets")
    {
        auto saved = user_preset("print.layer_height == 0.13");
        keep_applying_where_replaced(
            saved,
            user_preset("print.layer_height == 0.17", {"other-id"})
        );
        const auto condition = condition_of(saved);
        REQUIRE(condition.has_value());
        CHECK(holds(*condition, at_013));
        CHECK_FALSE(holds(*condition, at_017));
    }
}

// Fork issue #223: a preset saved to inherit from a system preset which is not evaluated stores nil
// for each disabled override a system preset may enable, so that it stays disabled when loaded,
// except for the overrides left out of the save.
TEST_CASE(
    "A preset inheriting from a system preset which is not evaluated keeps its overrides disabled",
    "[PresetSaver]"
)
{
    using namespace Slic3r::Domain::Preset;
    using Slic3r::Biz::Preset::IO::store_disabled_system_overrides;

    Slic3r::Domain::FilamentSettings source;
    source.overrides.set("deretract_speed", 25.);

    RootPresetNode system;
    system.origin = PresetOrigin::System;
    system.values = {{"retract_length_toolchange", 1.}, {"deretract_speed", 30.}};
    PresetNode variant;
    variant.values = {{"retract_lift", 0.2}};
    system.variants.push_back(variant);
    RootPresetNode user;
    user.origin = PresetOrigin::User;
    user.values = {{"retract_speed", 40.}};

    // The values the saver stores for the source: its enabled override.
    PresetValueMap values{{"deretract_speed", 25.}};
    store_disabled_system_overrides(values, source, {system, user}, {"retract_length_toolchange"});

    // A disabled override a variant of a system preset sets.
    REQUIRE(values.contains("retract_lift"));
    CHECK(std::holds_alternative<std::monostate>(values.at("retract_lift")));
    // An enabled override keeps its value.
    CHECK(values.at("deretract_speed") == PresetValue{25.});
    // Not stored: an override left out of the save, one only a user preset sets, and one no preset
    // sets.
    CHECK_FALSE(values.contains("retract_length_toolchange"));
    CHECK_FALSE(values.contains("retract_speed"));
    CHECK_FALSE(values.contains("retract_before_travel"));
    CHECK(values.size() == 2);
}
