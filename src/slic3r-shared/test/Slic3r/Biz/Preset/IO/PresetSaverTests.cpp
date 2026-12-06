#include <catch2/catch_test_macros.hpp>

#include "Slic3r/Biz/Expr/Eval.hpp"
#include "Slic3r/Biz/Expr/Parser.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"

#include <boost/variant/get.hpp>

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
