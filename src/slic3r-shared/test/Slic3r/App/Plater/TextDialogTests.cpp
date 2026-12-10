#include <catch2/catch_test_macros.hpp>

#include "Slic3r/App/Plater/TextDialog.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/InputTextField.hpp"
#include "Slic3r/App/Yoga/YogaComponentFixture.hpp"

#include <optional>
#include <string>
#include <vector>

using namespace Slic3r;
using App::Plater::TextDialog;

namespace {
// Items of the given type in the order of the dialog.
template <typename T>
void find_items(App::Yoga::Item& item, std::vector<T*>& result)
{
    if (auto* found = dynamic_cast<T*>(&item))
        result.push_back(found);
    // Children which are not items are null.
    for (App::Yoga::Item* child : item.items())
        if (child != nullptr)
            find_items(*child, result);
}

template <typename T>
std::vector<T*> items_of(App::Yoga::Item& item)
{
    std::vector<T*> result;
    find_items(item, result);
    return result;
}

Domain::FontDescriptor installed_font(const std::string& name)
{
    return Domain::FontDescriptor{
        .name = name,
        .path = name,
        .type = Domain::FontDescriptor::Type::wx_lin_font_descr
    };
}

// Two font families, the second one with two styles.
const Domain::FontList installed_fonts{
    installed_font("Alpha"),
    installed_font("Beta"),
    installed_font("Beta Bold")
};

struct TextDialogFixture : YogaComponentFixture
{
    TextDialogFixture()
    {
        dialog = window->emplace_back<TextDialog>();
        dialog->set_fonts(installed_fonts);
        dialog->callbacks().font_selection_changed = [this](const Domain::FontDescriptor& font)
        { selected = font; };
    }

    App::Yoga::ComboBox& font_combo()
    {
        const auto combos = items_of<App::Yoga::ComboBox>(*dialog);
        REQUIRE(combos.size() >= 2);
        return *combos[0];
    }

    App::Yoga::ComboBox& style_combo()
    {
        const auto combos = items_of<App::Yoga::ComboBox>(*dialog);
        REQUIRE(combos.size() >= 2);
        return *combos[1];
    }

    bool text_editable()
    {
        const auto editors = items_of<App::Yoga::InputTextField>(*dialog);
        REQUIRE_FALSE(editors.empty());
        return editors.front()->enabled();
    }

    TextDialog* dialog{nullptr};
    std::optional<Domain::FontDescriptor> selected;
};

// A font file, e.g. the font shipped with the application.
const Domain::FontDescriptor file_font{
    .name = "Noto Sans",
    .path = "NotoSans-Regular.ttf",
    .type = Domain::FontDescriptor::Type::file_path
};
} // namespace

TEST_CASE_METHOD(TextDialogFixture, "Text dialog edits a text with an open font file", "[Emboss]")
{
    dialog->set_font(file_font, false, true);

    CHECK(text_editable());
    REQUIRE(font_combo().items().size() == 4);
    CHECK(font_combo().items().front() == "Noto Sans");
    CHECK(font_combo().current_index() == 0);

    SECTION("an installed font is selected")
    {
        font_combo().callbacks().selection_changed(2);
        REQUIRE(selected.has_value());
        CHECK(selected->name == "Beta");
        CHECK(font_combo().current_index() == 2);
        CHECK(text_editable());
    }
    SECTION("the font file is selected again")
    {
        font_combo().callbacks().selection_changed(1);
        font_combo().callbacks().selection_changed(0);
        REQUIRE(selected.has_value());
        CHECK(*selected == file_font);
        CHECK(text_editable());
    }
    SECTION("the style of the font file is selected")
    {
        style_combo().callbacks().selection_changed(0);
        REQUIRE(selected.has_value());
        CHECK(*selected == file_font);
    }
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog locks a text whose font can not be opened",
    "[Emboss]"
)
{
    SECTION("with installed fonts")
    {
        dialog->set_font(file_font, false, false);

        CHECK_FALSE(text_editable());
        CHECK(font_combo().items().size() == 3);
        // An installed font can replace it.
        CHECK(font_combo().enabled());
    }
    SECTION("after it was open")
    {
        dialog->set_font(file_font, false, true);
        dialog->set_font(file_font, false, false);

        CHECK_FALSE(text_editable());
        CHECK(font_combo().enabled());
    }
    SECTION("without an installed font")
    {
        dialog->set_fonts({});
        dialog->set_font(file_font, false, true);
        REQUIRE(text_editable());
        dialog->set_font(file_font, false, false);

        CHECK_FALSE(text_editable());
        CHECK(font_combo().enabled());
    }
}

TEST_CASE_METHOD(TextDialogFixture, "Text dialog lists an installed font once", "[Emboss]")
{
    dialog->set_font(installed_font("Beta"), false, true);

    CHECK(text_editable());
    CHECK(font_combo().items().size() == 3);
    CHECK(font_combo().current_index() == 1);
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog edits a text with an open font file without an installed font",
    "[Emboss]"
)
{
    dialog->set_fonts({});
    dialog->set_font(file_font, false, true);

    CHECK(text_editable());
    CHECK(font_combo().items() == std::vector<std::string>{"Noto Sans"});
    CHECK(font_combo().current_index() == 0);
    style_combo().callbacks().selection_changed(0);
    REQUIRE(selected.has_value());
    CHECK(*selected == file_font);

    SECTION("the installed fonts are listed again")
    {
        dialog->set_fonts(installed_fonts);
        dialog->set_font(file_font, false, true);

        CHECK(text_editable());
        CHECK(font_combo().items().size() == 4);
        CHECK(font_combo().current_index() == 0);
    }
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog reverts a text with an open font file to the stored font",
    "[Emboss]"
)
{
    const Domain::FontDescriptor stored = installed_font("Beta Bold");
    dialog->set_font(stored, true);
    SECTION("the font file is shown") {}
    SECTION("the installed fonts are listed again")
    {
        dialog->set_fonts(installed_fonts);
    }
    dialog->set_font(file_font, false, true);
    REQUIRE(font_combo().current_index() == 0);

    // The style of the stored font is not one of the font file.
    CHECK_FALSE(style_combo().is_changed_value());
    style_combo().reset();
    CHECK((!selected.has_value() || *selected == file_font));

    REQUIRE(font_combo().is_changed_value());
    font_combo().reset();
    REQUIRE(selected.has_value());
    CHECK(selected->name == "Beta");
    CHECK(font_combo().current_index() == 2);

    // The family of the stored font is shown, its style is reverted next.
    REQUIRE(style_combo().is_changed_value());
    style_combo().reset();
    REQUIRE(selected.has_value());
    CHECK(*selected == stored);
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog reverts a text without a stored preset to its own font",
    "[Emboss]"
)
{
    // The stored preset of the previous text.
    dialog->set_font(installed_font("Beta Bold"), true);
    // A text whose preset is not stored, e.g. from a project of an other profile.
    dialog->set_font(file_font, true, true);

    CHECK_FALSE(font_combo().is_changed_value());
    CHECK_FALSE(style_combo().is_changed_value());
    font_combo().reset();
    CHECK((!selected.has_value() || *selected == file_font));
    CHECK(font_combo().current_index() == 0);
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog keeps the font to revert to of a text without a stored preset",
    "[Emboss]"
)
{
    // The text is selected, then an installed font is chosen. The dialog is filled again after the
    // mesh update or after a return to the project, maybe after a text of an other project.
    SECTION("an installed font")
    {
        const Domain::FontDescriptor original = installed_font("Alpha");
        dialog->set_font(original, true, true);
        dialog->set_fonts(installed_fonts);
        dialog->set_font(installed_font("Beta"), original, true);

        REQUIRE(font_combo().is_changed_value());
        font_combo().reset();
        REQUIRE(selected.has_value());
        CHECK(selected->name == "Alpha");
    }
    SECTION("a font file")
    {
        dialog->set_font(file_font, true, true);
        dialog->set_fonts(installed_fonts);
        dialog->set_font(installed_font("Beta"), file_font, true);

        // The font file is listed first again.
        CHECK(font_combo().current_index() == 2);
        REQUIRE(font_combo().is_changed_value());
        font_combo().reset();
        REQUIRE(selected.has_value());
        CHECK(*selected == file_font);
    }
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog shows no stored preset for a text without a stored preset",
    "[Emboss]"
)
{
    const std::vector<std::string> presets{"NORMAL", "MODERN"};
    const auto preset_combo = [this, &presets]() -> App::Yoga::ComboBox&
    {
        for (App::Yoga::ComboBox* combo : items_of<App::Yoga::ComboBox>(*dialog))
            if (combo->items() == presets)
                return *combo;
        FAIL("no preset selector");
        throw;
    };
    const int stored_count = static_cast<int>(presets.size());

    // The preset manager gives the number of presets as the index of no stored preset.
    dialog->set_presets(presets, stored_count);
    CHECK_FALSE(preset_combo().override_label().empty());
    CHECK(preset_combo().override_label() != "MODERN");

    // The name of the preset of the text, e.g. of a project from another profile.
    dialog->set_presets(presets, stored_count, "Shared preset");
    CHECK(preset_combo().override_label() == "Shared preset");

    // The user selects a stored preset, as the combo box does, which does not load, e.g. because
    // its font file was moved. The preset of the text stays shown.
    std::optional<int> selected_preset;
    bool loads                                   = false;
    dialog->callbacks().preset_selection_changed = [&selected_preset, &loads](int index)
    {
        selected_preset = index;
        return loads;
    };
    preset_combo().set_current_index(0);
    preset_combo().callbacks().selection_changed(0);
    CHECK(selected_preset == 0);
    CHECK(preset_combo().override_label() == "Shared preset");
    CHECK(preset_combo().current_index() == stored_count - 1); // clamped, no row highlighted

    // The selected stored preset loads.
    loads = true;
    preset_combo().set_current_index(0);
    preset_combo().callbacks().selection_changed(0);
    CHECK(preset_combo().override_label().empty());
    CHECK(preset_combo().current_index() == 0);

    // A stored preset which does not load leaves the previous stored preset shown.
    loads = false;
    preset_combo().set_current_index(1);
    preset_combo().callbacks().selection_changed(1);
    CHECK(preset_combo().override_label() == "NORMAL");
    CHECK(preset_combo().current_index() == 0);

    // A text whose preset has the name of a stored preset without using it, e.g. because the font
    // of the stored preset does not open, is told apart from the stored preset.
    dialog->set_presets(presets, stored_count, "NORMAL");
    const std::string same_name_label = preset_combo().override_label();
    CHECK(same_name_label != "NORMAL");
    // The marker is in front of the name, so a long clipped name does not hide it.
    const size_t name_at = same_name_label.find("NORMAL");
    CHECK(name_at != std::string::npos);
    CHECK(name_at > 0);

    // A stored preset is shown as selected.
    dialog->set_presets(presets, 1, "MODERN");
    CHECK(preset_combo().override_label().empty());
    CHECK(preset_combo().current_index() == 1);
}

TEST_CASE_METHOD(
    TextDialogFixture,
    "Text dialog lets the mouse wheel pass a stored preset which does not load",
    "[Emboss]"
)
{
    const std::vector<std::string> presets{"NORMAL", "MODERN", "BOLD"};
    dialog->set_presets(presets, 0);
    App::Yoga::ComboBox* preset_combo = nullptr;
    for (App::Yoga::ComboBox* combo : items_of<App::Yoga::ComboBox>(*dialog))
        if (combo->items() == presets)
            preset_combo = combo;
    REQUIRE(preset_combo != nullptr);

    // The font file of MODERN was moved.
    std::vector<int> attempts;
    dialog->callbacks().preset_selection_changed = [&attempts](int index)
    {
        attempts.push_back(index);
        return index != 1;
    };

    hover(preset_combo);
    mouse_wheel(1.f);
    CHECK(attempts == std::vector<int>{1});
    CHECK(preset_combo->override_label() == "NORMAL"); // the active preset stays shown
    CHECK(preset_combo->current_index() == 0);

    mouse_wheel(1.f);
    CHECK(attempts == std::vector<int>{1, 2});
    CHECK(preset_combo->override_label().empty());
    CHECK(preset_combo->current_index() == 2);
}
