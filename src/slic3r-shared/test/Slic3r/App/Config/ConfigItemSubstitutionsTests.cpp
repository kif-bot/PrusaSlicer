#include <catch2/catch_test_macros.hpp>

#include <Slic3r/App/Config/ConfigItemSubstitutions.hpp>
#include <Slic3r/Biz/IConfigBoxSetter.hpp>
#include <Slic3r/Domain/ConfigDefsFDM.hpp>

#include "../Yoga/YogaComponentFixture.hpp"

using namespace Slic3r;
using namespace Slic3r::Domain;

namespace {

/** @brief The editor, with its protected actions of the buttons. */
struct TestEditor : public App::ConfigItemSubstitutions
{
    using App::ConfigItemSubstitutions::add_substitution;
    using App::ConfigItemSubstitutions::ConfigItemSubstitutions;
};

/** @brief Hosts the G-code substitutions editor and applies the values it sets back to the item. */
struct ConfigItemSubstitutionsFixture : public YogaComponentFixture, public Biz::IConfigBoxSetter
{
    ConfigItemSubstitutionsFixture()
    {
        const auto& defs = get_defs_fdm().defs();
        const auto def   = std::ranges::find(defs, "gcode_substitutions", &ConfigItemDef::name);
        REQUIRE(def != defs.end());
        item.emplace(*def, def->location);
        editor = window->emplace_back<TestEditor>(0, *item, *this, std::vector<size_t>{0});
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
    TestEditor* editor = nullptr;
};

} // namespace

using Field  = App::ConfigItemSubstitutions::Field;
using Option = App::ConfigItemSubstitutions::Option;
using Values = std::vector<std::string>;

// A project or a configuration may hold a value whose last substitution is incomplete. The editor
// shows it with the missing fields empty.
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
    CHECK(editor->at(0).incomplete_values == Values{"find", "replace", "i"});

    // The same number of substitutions, the rows are updated.
    REQUIRE_NOTHROW(set_value({"other", "value"}));
    REQUIRE(editor->size() == 1);
    CHECK(editor->at(0).find == "other");
    CHECK(editor->at(0).replace == "value");
    CHECK_FALSE(editor->at(0).case_insensitive);
    CHECK(editor->at(0).incomplete_values == Values{"other", "value"});

    REQUIRE_NOTHROW(set_value({"a", "b", "", "", "c", "d", "", "", "M107"}));
    REQUIRE(editor->size() == 3);
    CHECK_FALSE(editor->at(0).incomplete_values.has_value());
    CHECK(editor->at(2).find == "M107");
    CHECK(editor->at(2).incomplete_values == Values{"M107"});
}

// The incomplete substitution must not become a substitution changing the G-code by an edit: it
// is kept as it is until it is removed, so the value stays invalid.
TEST_CASE_METHOD(
    ConfigItemSubstitutionsFixture,
    "ConfigItemSubstitutions: keeps an incomplete substitution as it is"
)
{
    set_value({"a", "b", "", "", "M107"});
    REQUIRE(editor->size() == 2);

    // An edit of another substitution.
    editor->set_field(0, Field::Notes, "n");
    CHECK(item->get<Values>() == Values{"a", "b", "", "n", "M107"});
    editor->set_option(0, Option::CaseInsensitive, true);
    CHECK(item->get<Values>() == Values{"a", "b", "I", "n", "M107"});

    // An edit of the incomplete substitution.
    editor->set_field(1, Field::Notes, "notes");
    editor->set_field(1, Field::Replace, "M106");
    editor->set_option(1, Option::RegExp, true);
    CHECK(item->get<Values>() == Values{"a", "b", "I", "n", "M107"});

    // A new substitution is added before it, which keeps it incomplete.
    editor->add_substitution();
    CHECK(item->get<Values>() == Values{"a", "b", "I", "n", "", "", "", "", "M107"});
    REQUIRE(editor->size() == 3);
    CHECK(editor->at(2).incomplete_values == Values{"M107"});

    // Removing it makes the value valid.
    editor->remove_substitution(2);
    CHECK(item->get<Values>() == Values{"a", "b", "I", "n", "", "", "", ""});
    REQUIRE(editor->size() == 2);
    CHECK_FALSE(editor->at(1).incomplete_values.has_value());
}
