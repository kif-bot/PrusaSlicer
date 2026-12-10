#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/Config/ConfigItemSubstitutions.hpp>
#include <Slic3r/Biz/IConfigBoxSetter.hpp>
#include <Slic3r/Domain/ConfigDefsFDM.hpp>

#include "../Yoga/YogaComponentFixture.hpp"

using namespace Slic3r;
using namespace Slic3r::Domain;

namespace {

/** @brief Hosts the G-code substitutions editor and applies the values it sets back to the item. */
struct ConfigItemSubstitutionsFixture : public YogaComponentFixture, public Biz::IConfigBoxSetter
{
    ConfigItemSubstitutionsFixture()
    {
        const auto& defs = get_defs_fdm().defs();
        const auto def   = std::ranges::find(defs, "gcode_substitutions", &ConfigItemDef::name);
        REQUIRE(def != defs.end());
        item.emplace(*def, def->location);
        editor = window->emplace_back<App::ConfigItemSubstitutions>(
            0,
            *item,
            *this,
            std::vector<size_t>{0}
        );
    }

    void set_value(const std::vector<std::string>& value)
    {
        item->set(value);
        editor->set_state(*item);
        render();
    }

    const ConfigValue* get_override_original_value(const ConfigItem&, size_t) const override
    {
        return nullptr;
    }

    void
    set_item_value(const ConfigItem&, const ConfigValue& value, const std::vector<size_t>&) override
    {
        value.visit([&](const auto& typed) { item->set(typed); });
        editor->set_state(*item);
    }

    void set_item_override(const ConfigItem&, bool, size_t) override {}

    std::optional<ConfigItem> item;
    App::ConfigItemSubstitutions* editor = nullptr;
};

} // namespace

// A project or a configuration may hold a value whose last substitution is incomplete. The editor
// shows it with the missing fields empty, and editing it completes it.
TEST_CASE_METHOD(
    ConfigItemSubstitutionsFixture,
    "ConfigItemSubstitutions: shows an incomplete substitution"
)
{
    REQUIRE_NOTHROW(set_value({"find", "replace", "i"}));
    REQUIRE(editor->size() == 1);
    CHECK(editor->at(0).find == "find");
    CHECK(editor->at(0).replace == "replace");
    CHECK(editor->at(0).case_insensitive);
    CHECK(editor->at(0).notes.empty());

    // The same number of substitutions, the rows are updated.
    REQUIRE_NOTHROW(set_value({"other", "value"}));
    REQUIRE(editor->size() == 1);
    CHECK(editor->at(0).find == "other");
    CHECK(editor->at(0).replace == "value");
    CHECK_FALSE(editor->at(0).case_insensitive);

    REQUIRE_NOTHROW(set_value({"a", "b", "", "", "c"}));
    REQUIRE(editor->size() == 2);
    CHECK(editor->at(1).find == "c");
    CHECK(editor->at(1).replace.empty());

    editor->set_field(1, App::ConfigItemSubstitutions::Field::Notes, "notes");
    CHECK(
        item->get<std::vector<std::string>>()
        == std::vector<std::string>{"a", "b", "", "", "c", "", "", "notes"}
    );
}

// Probe for the base commit: a complete substitution followed by an incomplete one.
TEST_CASE_METHOD(
    ConfigItemSubstitutionsFixture,
    "ConfigItemSubstitutions: shows a complete substitution followed by an incomplete one"
)
{
    REQUIRE_NOTHROW(set_value({"a", "b", "", "", "M107"}));
    CHECK(editor->size() == 2);
}
