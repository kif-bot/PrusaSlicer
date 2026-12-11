#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "GCodePostProcessorTestUtils.hpp"

#include "Slic3r/App/Lua/PluginDialog.hpp"
#include "Slic3r/App/Lua/PostProcessorList.hpp"
#include "Slic3r/App/Yoga/Validator.hpp"
#include "Slic3r/Domain/PostProcessorEntry.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Test::PostProcessors;
using App::Lua::InstalledPostProcessor;
using App::Lua::PostProcessorListRow;
using Catch::Matchers::ContainsSubstring;
using Domain::PostProcessorIssueKind;
using Domain::PostProcessorList;

namespace {

Domain::Preset::HwPrinterConfig printer(const std::string& model)
{
    Domain::Preset::HwPrinterConfig hw_config;
    hw_config.model = {.model = model, .base_model = model};
    return hw_config;
}

std::vector<PostProcessorListRow>
rows(const Plugins& plugins, const std::vector<std::string>& values, PostProcessorList list)
{
    return App::Lua::post_processor_list_rows(list, values, plugins.resolver, printer("COREONE"));
}

InstalledPostProcessor installed(const Plugins& plugins, const std::string& id)
{
    const std::vector<InstalledPostProcessor> all{plugins.resolver.installed(printer("COREONE"))};
    const auto it{std::ranges::find(all, BUNDLE + "." + id, &InstalledPostProcessor::id)};
    REQUIRE(it != all.end());
    return *it;
}

std::string disabled(const std::string& plugin)
{
    return *Domain::edit_post_processor_entry(
        entry(plugin),
        [](Domain::PostProcessorEntry& e) { e.enabled = false; }
    );
}

} // namespace

TEST_CASE("The list editor shows every entry with its problem", "[PostProcessorList]")
{
    Plugins plugins;
    const std::string invalid{R"({"plugin":"org.test.x","version":"1.2."})"};
    const std::string invalid_disabled{R"({"plugin":"x","enabled":false})"};
    const std::vector<std::string> values{
        entry("edit"),
        entry("org.test.missing.plugin"),
        disabled("org.test.missing.other"),
        invalid,
        invalid_disabled,
        entry("identity", {}, "2.0.0"),
        entry("edit", {{"unknown", 1}}),
    };

    for (const PostProcessorList list : {PostProcessorList::Print, PostProcessorList::Printer}) {
        const std::vector<PostProcessorListRow> shown{rows(plugins, values, list)};
        // Nothing is dropped, every entry keeps its text.
        REQUIRE(shown.size() == values.size());
        for (size_t i = 0; i < values.size(); ++i)
            CHECK(shown[i].text == values[i]);

        CHECK(shown[0].title == "Edit");
        CHECK(shown[0].enabled);
        CHECK_FALSE(shown[0].problem);
        CHECK(shown[0].warnings.empty());
        REQUIRE(shown[0].installed);
        CHECK(shown[0].installed->bundle_version == "1.2.0");

        // Shown as missing, with the id of the entry.
        CHECK(shown[1].title == "org.test.missing.plugin");
        CHECK(shown[1].problem == PostProcessorIssueKind::NotInstalled);
        CHECK_THAT(shown[1].problem_message, ContainsSubstring("is not installed"));
        CHECK_FALSE(shown[1].installed);
        // A disabled entry shows what would keep it from running too.
        CHECK_FALSE(shown[2].enabled);
        CHECK(shown[2].problem == PostProcessorIssueKind::NotInstalled);

        // Invalid entries stay, marked with their error (D20).
        CHECK_FALSE(shown[3].entry);
        CHECK(shown[3].enabled);
        CHECK(shown[3].problem == PostProcessorIssueKind::InvalidEntry);
        CHECK_THAT(shown[3].problem_message, ContainsSubstring("\"version\""));
        CHECK_FALSE(shown[4].entry);
        CHECK_FALSE(shown[4].enabled);
        CHECK(shown[4].problem == PostProcessorIssueKind::InvalidEntry);

        // Warnings of the slicing, at their entries.
        CHECK_FALSE(shown[5].problem);
        REQUIRE(shown[5].warnings.size() == 1);
        CHECK_THAT(shown[5].warnings[0], ContainsSubstring("configured for version 2.0.0"));
        REQUIRE(shown[6].warnings.size() == 1);
        CHECK_THAT(shown[6].warnings[0], ContainsSubstring("no parameter unknown"));
    }
}

TEST_CASE("The list editor checks the condition for the printer", "[PostProcessorList]")
{
    Plugins plugins;
    const std::vector<std::string> values{entry("printer_condition")};
    CHECK_FALSE(rows(plugins, values, PostProcessorList::Print)[0].problem);

    const std::vector<PostProcessorListRow> other{App::Lua::post_processor_list_rows(
        PostProcessorList::Print,
        values,
        plugins.resolver,
        printer("MK4S")
    )};
    CHECK(other[0].problem == PostProcessorIssueKind::NotCompatible);
    CHECK(other[0].title == "Printer condition");

    // Add offers only the post-processors for the printer, by title.
    const auto ids = [&plugins](const std::string& model)
    {
        std::vector<std::string> result;
        for (const InstalledPostProcessor& p :
             App::Lua::addable_post_processors(plugins.resolver, printer(model)))
            result.push_back(p.id);
        return result;
    };
    const std::vector<std::string> coreone{ids("COREONE")};
    const std::vector<std::string> mk4s{ids("MK4S")};
    CHECK(std::ranges::find(coreone, BUNDLE + ".printer_condition") != coreone.end());
    CHECK(std::ranges::find(mk4s, BUNDLE + ".printer_condition") == mk4s.end());
    CHECK(std::ranges::find(mk4s, BUNDLE + ".identity") != mk4s.end());
    // A bundle which is not loaded offers nothing.
    CHECK(std::ranges::find(mk4s, "org.test.future.identity") == mk4s.end());
    std::vector<std::string> titles;
    for (const InstalledPostProcessor& p :
         App::Lua::addable_post_processors(plugins.resolver, printer("MK4S")))
        titles.push_back(p.title);
    CHECK(std::ranges::is_sorted(titles));
}

TEST_CASE("The list editor adds, removes and moves entries", "[PostProcessorList]")
{
    Plugins plugins;
    const std::string invalid{"not json"};
    std::vector<std::string> values{entry("identity"), invalid};

    values = App::Lua::add_post_processor(values, installed(plugins, "edit"));
    REQUIRE(values.size() == 3);
    const auto added{Domain::PostProcessorEntry::parse(values[2])};
    REQUIRE(added);
    CHECK(added->plugin == BUNDLE + ".edit");
    CHECK(added->version == "1.2.0");
    CHECK(added->enabled);
    CHECK(added->params.empty());
    // The entries before are unchanged, also the invalid one.
    CHECK(values[0] == entry("identity"));
    CHECK(values[1] == invalid);

    // Duplicates are allowed (spec E06, D8).
    CHECK(App::Lua::add_post_processor(values, installed(plugins, "edit")).size() == 4);

    // A plugin id or version an entry cannot store adds nothing instead of an invalid entry.
    InstalledPostProcessor bad_id{installed(plugins, "edit")};
    bad_id.id = BUNDLE + ".with space";
    CHECK(App::Lua::add_post_processor(values, bad_id) == values);
    InstalledPostProcessor bad_version{installed(plugins, "edit")};
    bad_version.bundle_version = "1.2.";
    CHECK(App::Lua::add_post_processor(values, bad_version) == values);

    const std::vector<std::string> up{App::Lua::move_post_processor(values, 2, true)};
    CHECK(up == std::vector<std::string>{values[0], values[2], values[1]});
    const std::vector<std::string> down{App::Lua::move_post_processor(values, 0, false)};
    CHECK(down == std::vector<std::string>{values[1], values[0], values[2]});
    CHECK(App::Lua::move_post_processor(values, 0, true) == values);
    CHECK(App::Lua::move_post_processor(values, 2, false) == values);
    CHECK(App::Lua::move_post_processor(values, 5, true) == values);
    // An invalid entry can only be removed (D20).
    CHECK(App::Lua::move_post_processor(values, 1, true) == values);
    CHECK(App::Lua::move_post_processor(values, 1, false) == values);

    // An invalid entry can be removed.
    CHECK(
        App::Lua::remove_post_processor(values, 1) == std::vector<std::string>{values[0], values[2]}
    );
    CHECK(App::Lua::remove_post_processor(values, 3) == values);
}

TEST_CASE("The list editor enables and disables entries", "[PostProcessorList]")
{
    Plugins plugins;
    const std::vector<std::string> values{entry("identity"), "not json"};

    const auto off{App::Lua::set_post_processor_enabled(values, 0, false)};
    REQUIRE(off);
    CHECK_FALSE(Domain::PostProcessorEntry::parse((*off)[0])->enabled);
    CHECK((*off)[1] == values[1]);
    // A disabled entry is not in the plan.
    CHECK(resolve(plugins, *off).entries.empty());

    const auto on{App::Lua::set_post_processor_enabled(*off, 0, true)};
    REQUIRE(on);
    CHECK(Domain::PostProcessorEntry::parse((*on)[0])->enabled);
    CHECK(resolve(plugins, *on).entries.size() == 1);

    // An invalid entry is not changed (D20).
    CHECK_FALSE(App::Lua::set_post_processor_enabled(values, 1, false));
    CHECK_FALSE(App::Lua::set_post_processor_enabled(values, 2, false));
}

TEST_CASE(
    "The list editor stores the parameters which differ from the defaults",
    "[PostProcessorList]"
)
{
    Plugins plugins;
    const InstalledPostProcessor edit{installed(plugins, "edit")};
    const std::vector<std::string> values{
        entry("edit", {{"factor", 3}, {"unknown", true}}, "1.0.0"),
    };
    const auto parsed{Domain::PostProcessorEntry::parse(values[0])};
    REQUIRE(parsed);

    // The dialog shows the values of the entry, an int as a float, and the defaults.
    const App::Lua::PluginParamValueMap shown{
        App::Lua::post_processor_dialog_values(*parsed, edit)
    };
    CHECK(shown.size() == 2);
    CHECK(std::get<double>(shown.at("factor")) == 3.);
    CHECK(std::get<std::string>(shown.at("marker")) == "MARK");

    SECTION("a value equal to the default is not stored")
    {
        App::Lua::PluginParamValueMap changed{shown};
        changed["factor"] = 1.;
        changed["marker"] = std::string{"LAYER"};
        const auto edited{App::Lua::set_post_processor_params(values, 0, changed, edit)};
        REQUIRE(edited);
        const auto entry{Domain::PostProcessorEntry::parse((*edited)[0])};
        REQUIRE(entry);
        CHECK(
            entry->params
            == Domain::PostProcessorParams{{"marker", std::string{"LAYER"}}, {"unknown", true}}
        );
        // The version of the installed bundle, the entry was edited with it.
        CHECK(entry->version == "1.2.0");
        // The plan runs with the edited parameters.
        const Domain::PostProcessPlan plan{resolve(plugins, *edited)};
        REQUIRE(plan.entries.size() == 1);
        CHECK(
            plan.entries[0].params
            == Domain::PostProcessorParams{{"factor", 1.}, {"marker", std::string{"LAYER"}}}
        );
    }
    SECTION("the dialog values of a wrong type are the defaults")
    {
        const auto wrong{Domain::PostProcessorEntry::parse(
            entry("edit", {{"factor", std::string{"fast"}}, {"marker", 5}})
        )};
        REQUIRE(wrong);
        const App::Lua::PluginParamValueMap defaults{
            App::Lua::post_processor_dialog_values(*wrong, edit)
        };
        CHECK(std::get<double>(defaults.at("factor")) == 1.);
        CHECK(std::get<std::string>(defaults.at("marker")) == "MARK");
    }
    SECTION("an invalid entry is not changed")
    {
        CHECK_FALSE(App::Lua::set_post_processor_params({"not json"}, 0, shown, edit));
        CHECK_FALSE(App::Lua::set_post_processor_params(values, 1, shown, edit));
    }
    SECTION("an entry of another post-processor is not changed")
    {
        const std::vector<std::string> other{entry("identity", {}, "1.0.0")};
        CHECK_FALSE(App::Lua::set_post_processor_params(other, 0, shown, edit));
    }
}

TEST_CASE(
    "The parameters dialog shows the parameters as the slicing reads them",
    "[PostProcessorList]"
)
{
    using App::Lua::PluginParamDef;
    using App::Lua::PluginParamValue;
    InstalledPostProcessor post_processor{
        .id             = "org.test.params.check",
        .title          = "Check",
        .bundle_version = "1.0.0",
        .params         = {
            PluginParamDef{.name = "ratio", .type = "double", .default_value = 0.5},
            PluginParamDef{.name = "count", .type = "float", .default_value = 2},
            // The default decides: the slicing reads a bool.
            PluginParamDef{.name = "flag", .type = "string", .default_value = true},
            PluginParamDef{
                        .name          = "font",
                        .type          = "font",
                        .default_value = Domain::FontDescriptor{.name = "Sans"}
            },
            PluginParamDef{.name = "tiny", .type = "float", .default_value = 0.0000001},
        },
    };
    const std::vector<PluginParamDef> shown{App::Lua::post_processor_dialog_params(post_processor)};
    REQUIRE(shown.size() == 4);
    CHECK(shown[0].name == "ratio");
    CHECK(shown[0].type == "float");
    CHECK(shown[0].default_value == PluginParamValue{0.5});
    CHECK(shown[1].type == "float");
    CHECK(shown[1].default_value == PluginParamValue{2.});
    CHECK(shown[2].type == "bool");
    CHECK(shown[2].default_value == PluginParamValue{true});
    // A font is not a parameter of a post-processor: not shown.
    CHECK(shown[3].name == "tiny");

    Domain::PostProcessorEntry configured;
    configured.plugin  = post_processor.id;
    configured.version = "1.0.0";
    configured.params.insert_or_assign("font", std::string{"Serif"});
    configured.params.insert_or_assign("ratio", 0.25);
    const std::vector<std::string> values{configured.serialize()};

    // Applied unchanged: the values are kept exactly, the font is not touched.
    const App::Lua::PluginParamValueMap dialog{
        App::Lua::post_processor_dialog_values(configured, post_processor)
    };
    CHECK(dialog.at("tiny") == PluginParamValue{0.0000001});
    const auto applied{App::Lua::set_post_processor_params(values, 0, dialog, post_processor)};
    REQUIRE(applied);
    const auto entry{Domain::PostProcessorEntry::parse((*applied)[0])};
    REQUIRE(entry);
    CHECK(
        entry->params
        == Domain::PostProcessorParams{{"font", std::string{"Serif"}}, {"ratio", 0.25}}
    );
}

TEST_CASE("The parameters dialog leaves out a choice without choices", "[PostProcessorList]")
{
    using App::Lua::PluginParamDef;
    using App::Lua::PluginParamValue;
    InstalledPostProcessor post_processor{
        .id             = "org.test.params.choice",
        .title          = "Choice",
        .bundle_version = "1.0.0",
        .params         = {
            // No allowed values, e.g. a mistyped key: there is nothing to choose from.
            PluginParamDef{.name = "empty", .type = "combobox", .default_value = std::string{"a"}},
            PluginParamDef{
                        .name           = "mode",
                        .type           = "combobox",
                        .default_value  = std::string{"fast"},
                        .allowed_values = {"fast", "slow"}
            },
            // The slicing reads an int: shown as an int.
            PluginParamDef{
                        .name           = "level",
                        .type           = "combobox",
                        .default_value  = 2,
                        .allowed_values = {"1", "2"}
            },
        },
    };
    const std::vector<PluginParamDef> shown{App::Lua::post_processor_dialog_params(post_processor)};
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].name == "mode");
    CHECK(shown[0].type == "combobox");
    CHECK(shown[0].allowed_values == std::vector<std::string>{"fast", "slow"});
    CHECK(shown[1].name == "level");
    CHECK(shown[1].type == "int");
    CHECK(shown[1].default_value == PluginParamValue{2});

    // The dialog returns only what it shows; the configured value of the other one is kept.
    Domain::PostProcessorEntry configured;
    configured.plugin  = post_processor.id;
    configured.version = "1.0.0";
    configured.params.insert_or_assign("empty", std::string{"b"});
    const std::vector<std::string> values{configured.serialize()};
    const App::Lua::PluginParamValueMap dialog{
        {"mode", PluginParamValue{std::string{"slow"}}},
        {"level", PluginParamValue{2}},
    };
    const auto applied{App::Lua::set_post_processor_params(values, 0, dialog, post_processor)};
    REQUIRE(applied);
    const auto entry{Domain::PostProcessorEntry::parse((*applied)[0])};
    REQUIRE(entry);
    CHECK(
        entry->params
        == Domain::PostProcessorParams{{"empty", std::string{"b"}}, {"mode", std::string{"slow"}}}
    );
}

TEST_CASE(
    "The parameters dialog keeps a value an entry cannot store as configured",
    "[PostProcessorList]"
)
{
    using App::Lua::PluginParamDef;
    using App::Lua::PluginParamValue;
    // E.g. a plugin file saved in Latin-1: its "°C" is the single byte 0xB0.
    const std::string latin1_degrees{
        "\xB0"
        "C"
    };
    InstalledPostProcessor post_processor{
        .id             = "org.test.params.unit",
        .title          = "Unit",
        .bundle_version = "1.0.0",
        .params         = {
            PluginParamDef{
                        .name           = "unit",
                        .type           = "combobox",
                        .default_value  = std::string{"plain"},
                        .allowed_values = {"plain", "mm", latin1_degrees}
            },
            PluginParamDef{
                        .name           = "latin",
                        .type           = "combobox",
                        .default_value  = latin1_degrees,
                        .allowed_values = {"plain", latin1_degrees}
            },
            PluginParamDef{.name = "ratio", .type = "float", .default_value = 0.5},
        },
    };
    Domain::PostProcessorEntry configured;
    configured.plugin  = post_processor.id;
    configured.version = "1.0.0";
    configured.params.insert_or_assign("unit", std::string{"mm"});
    configured.params.insert_or_assign("latin", std::string{"plain"});
    configured.params.insert_or_assign("ratio", 0.25);
    const std::vector<std::string> values{configured.serialize()};

    const auto apply = [&](const App::Lua::PluginParamValueMap& dialog)
    {
        tl::expected<std::vector<std::string>, std::string> applied;
        REQUIRE_NOTHROW(
            applied = App::Lua::set_post_processor_params(values, 0, dialog, post_processor)
        );
        REQUIRE(applied);
        const auto entry{Domain::PostProcessorEntry::parse((*applied)[0])};
        REQUIRE(entry);
        return entry->params;
    };
    // A choice which is not UTF-8 and the result of 0/0 or 1/0 in a number field: the entry
    // keeps what it had and stays valid.
    for (const double number :
         {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
    {
        CHECK(
            apply({{"unit", PluginParamValue{latin1_degrees}}, {"ratio", PluginParamValue{number}}})
            == configured.params
        );
    }
    // The default is not stored, also when it is not UTF-8: choosing it removes the value.
    const Domain::PostProcessorParams chosen_default{
        apply({{"latin", PluginParamValue{latin1_degrees}}})
    };
    CHECK_FALSE(chosen_default.contains("latin"));
    CHECK(chosen_default.at("unit") == Domain::PostProcessorParamValue{std::string{"mm"}});
    // Other values are stored as usual.
    CHECK(
        apply({{"unit", PluginParamValue{std::string{"plain"}}}, {"ratio", PluginParamValue{0.75}}})
        == Domain::PostProcessorParams{{"latin", std::string{"plain"}}, {"ratio", 0.75}}
    );
}

TEST_CASE("The parameters dialog shows a float without rounding it", "[PostProcessorList]")
{
    for (const double value : {0.0000001, 0.1, 1. / 3., 123456.789012345, -2.5e-12, 1e300}) {
        const std::string text{App::Lua::Details::number_text(value)};
        App::Yoga::DoubleValidator validator;
        validator.process(text);
        CHECK(validator.value() == value);
    }
}
