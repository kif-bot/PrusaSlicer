
#include "Slic3r/App/Plater/TextDialog.hpp"
#include "Slic3r/App/Plater/DialogUtils.hpp"

#include "Slic3r/App/Yoga/InputTextField.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/Validator.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/ScrollArea.hpp"

#include "Slic3r/Biz/I18N/I18N.hpp"
#include <fmt/format.h>

#include <algorithm>

#include <imgui_internal.h>

using namespace Slic3r::App::Yoga;
using namespace Slic3r::Biz;

namespace {
constexpr double SURFACE_DISTANCE_STEP = 0.01;
} // namespace

namespace Slic3r::App::Plater {

TextDialog::Callbacks& TextDialog::callbacks()
{
    return m_callbacks;
}

TextDialog::TextDialog() : GizmoWindow()
{
    set_object_name("TextDialog");
    content()->set_gap(2.f * gap_size());

    m_editor = content()->emplace_back<InputTextField>();
    m_editor->set_height(100); // set multi-line mode
    m_editor->set_input_flags(m_editor->input_flags() | ImGuiInputTextFlags_Multiline);
    m_editor->set_flex_shrink(0.f);
    m_editor->callbacks().text_changed = [this]()
    {
        if (m_callbacks.text_changed)
            m_callbacks.text_changed(m_editor->text());
    };

    m_editor_warning = m_editor->emplace_back<LayoutButton>(
        "",
        Render::Icon::WarningMarker,
        "Some warning tooltips"
    );
    m_editor_warning->set_min_width(24);
    m_editor_warning->set_min_height(24);
    m_editor_warning->set_self_align(YGAlignFlexEnd);
    m_editor_warning->set_flex_shrink(0.f);
    m_editor_warning->set_visible(false);

    Item* font_settings_panel = add_non_shrinked_wrap(content(), Orientation::Vertical, gap_size());

    m_font_row = add_row_with_combo_box(
        _u8L("Font"),
        font_settings_panel,
        &m_font,
        _u8L("Revert font changes.")
    );
    m_font->set_wheel_enabled(false);
    m_font->callbacks().selection_changed = [this](int index)
    {
        const Domain::FontDescriptor* selected = font_of_item(index);
        if (selected == nullptr)
            return; // should not happend
        // set_font() can change the items, keep a copy.
        const Domain::FontDescriptor font = *selected;
        set_font(font, false, font_is_unlisted(font));
        if (m_callbacks.font_selection_changed)
            m_callbacks.font_selection_changed(font);
    };

    add_row_with_combo_box(
        _u8L("Style"),
        font_settings_panel,
        &m_style,
        _u8L("Revert style changes.")
    );
    m_style->callbacks().selection_changed = [this](int index)
    {
        // Only a style of the selected font, e.g. Revert can pass a stale index.
        if (index < 0 || static_cast<size_t>(index) >= m_style->items().size())
            return;
        // The styles of a font follow it in the font combo box.
        const Domain::FontDescriptor* font = font_of_item(m_font->current_index() + index);
        if (m_callbacks.font_selection_changed && font != nullptr)
            m_callbacks.font_selection_changed(*font);
    };

    add_row_with_spin_double(
        _u8L("Height"),
        font_settings_panel,
        &m_height,
        _u8L("mm"),
        _u8L("Revert text size"),
        0.1,
        100.,
        0.1,
        1.
    );

    m_height->callbacks().text_edited = [this]()
    {
        double height = std::stod(m_height->text());
        if (m_use_inches)
            height *= INCH_TO_MM;
        if (m_callbacks.height_changed)
            m_callbacks.height_changed(height);
    };

    add_row_with_spin_double(
        _u8L("Depth"),
        font_settings_panel,
        &m_depth,
        _u8L("mm"),
        _u8L("Revert embossed depth"),
        0.1,
        100.,
        0.1,
        1.
    );

    m_depth->callbacks().text_edited = [this]()
    {
        double depth = std::stod(m_depth->text());
        if (m_use_inches)
            depth *= INCH_TO_MM;
        if (m_callbacks.depth_changed)
            m_callbacks.depth_changed(depth);
    };

    Item* advanced_btn_wrap = content()->emplace_back<Item>();
    advanced_btn_wrap->set_flex_shrink(0.f);
    m_advanced = advanced_btn_wrap->emplace_back<ToggleButton>(_u8L("Advanced"));
    m_advanced->callbacks().checked_changed = [this](bool checked)
    { m_advanced_panel->set_visible(checked); };

    add_advanced_panel();

    add_separator(content());

    add_row_with_combo_box(_u8L("Preset"), content(), &m_preset);
    m_preset->callbacks().selection_changed = [this](int index)
    {
        if (m_callbacks.preset_selection_changed && !m_callbacks.preset_selection_changed(index)) {
            // The active preset did not change, so it stays shown. The mouse wheel continues from the
            // rejected preset to reach the presets after it.
            m_preset->set_current_index(m_shown_preset_index);
            m_preset->set_override_label(
                m_shown_preset_label.empty() ?
                    m_preset->items().at(m_preset->current_index()) :
                    m_shown_preset_label,
                index
            );
            return;
        }
        // The selected stored preset is shown.
        m_shown_preset_index = index;
        m_shown_preset_label.clear();
        m_preset->set_override_label({});
    };

    Item* buttons = add_labeled_row(content(), {})->emplace_back<Item>();
    buttons->set_gap(gap_size());
    m_save_as_new_btn = buttons->emplace_back<LayoutButton>(
        "",
        Render::Icon::NewBtnIcon,
        _u8L("Save as new preset")
    );
    m_save_as_new_btn->callbacks().action = [this]()
    {
        if (m_callbacks.save_preset_as)
            m_callbacks.save_preset_as();
    };

    m_save_btn =
        buttons->emplace_back<LayoutButton>("", Render::Icon::TobBarSave, _u8L("Save preset"));
    m_save_btn->callbacks().action = [this]()
    {
        if (m_callbacks.save_preset)
            m_callbacks.save_preset();
    };

    m_rename_btn = buttons->emplace_back<LayoutButton>(
        std::string{},
        Render::Icon::SliderFloatEditBtnIcon,
        _u8L("Rename current preset.")
    );
    m_rename_btn->callbacks().action = [this]()
    {
        if (m_callbacks.rename_preset)
            m_callbacks.rename_preset();
    };

    m_delete_btn = buttons->emplace_back<LayoutButton>(
        std::string{},
        Render::Icon::DeleteBtnIcon,
        _u8L("Remove preset")
    );
    m_delete_btn->callbacks().action = [this]()
    {
        if (m_callbacks.delete_preset)
            m_callbacks.delete_preset();
    };

    for (LayoutButton* btn :
         {m_save_as_new_btn, m_save_btn, m_rename_btn, m_delete_btn, m_lock_offset_btn})
    {
        btn->set_min_width(24);
        btn->set_min_height(24);
    }

    add_part_specific_panel();

    // update limits
    update_units(true);
    update_units(false);
    update_angle(true);
    update_angle(false);
}

void TextDialog::add_advanced_panel()
{
    m_advanced_panel = add_non_shrinked_wrap(content(), Orientation::Vertical, gap_size());
    m_advanced_panel->set_flex_grow(1.f);
    m_advanced_panel->set_visible(false);

    m_use_surface_row = add_row_with_toggle_button(
        _u8L("Use surface"),
        m_advanced_panel,
        &m_use_surface,
        _u8L("Revert using of model surface.")
    );
    m_use_surface->set_tooltip(_u8L(
        "If checked,\n"
        "model surface under the text's shape is shift in the embossing direction,\n"
        "otherwise text is flat and you have to deal with distance from surface."
    ));
    m_use_surface->callbacks().checked_changed = [this](bool checked)
    {
        if (m_callbacks.use_surface_checked)
            m_callbacks.use_surface_checked(checked);
    };

    m_per_glyph_row = add_row_with_toggle_button(
        _u8L("Per glyph"),
        m_advanced_panel,
        &m_per_glyph,
        _u8L("Revert transformation per glyph.")
    );
    m_per_glyph->set_tooltip(_u8L(
        "If checked,\n"
        "each letter (glyph) has an independent orthogonal projection;\n"
        "otherwise, the whole text has the same orthogonal projection."
    ));
    m_per_glyph->callbacks().checked_changed = [this](bool checked)
    {
        if (m_callbacks.per_glyph_checked)
            m_callbacks.per_glyph_checked(checked);
    };

    Item* alignment_row = add_labeled_row(m_advanced_panel, _u8L("Alignment"));
    Item* wrap_row_item = add_flex_shrinked_wrap(alignment_row);

    m_align = wrap_row_item->emplace_back<AlignmentButtons>();
    m_align->set_revert_button(add_revert_btn(wrap_row_item, _u8L("Revert alignment.")));
    m_align->callbacks().align_changed = [this](const Domain::FontProp::Align& align)
    {
        if (m_callbacks.align_changed)
            m_callbacks.align_changed(align);
    };

    add_row_with_slider(
        m_advanced_panel,
        &m_char_gap,
        _u8L("Char gap"),
        _u8L("mm"),
        _u8L("Revert gap between characters")
    );

    m_char_gap->callbacks().value_changed = [this](double value)
    {
        if (m_callbacks.char_gap_changed)
            m_callbacks.char_gap_changed(value);
    };
    // m_char_gap->set_tooltip(_u8L("Additional distance between characters"));

    m_line_gap_row = add_row_with_slider(
        m_advanced_panel,
        &m_line_gap,
        _u8L("Line gap"),
        _u8L("mm"),
        _u8L("Revert gap between lines")
    );
    m_line_gap->callbacks().value_changed = [this](double value)
    {
        if (m_callbacks.line_gap_changed)
            m_callbacks.line_gap_changed(value);
    };
    // m_line_gap->set_tooltip(_u8L("Additional distance between lines"));

    add_row_with_slider(
        m_advanced_panel,
        &m_boldness,
        _u8L("Boldness"),
        _u8L("mm"),
        _u8L("Undo boldness")
    );
    m_boldness->callbacks().value_changed = [this](double value)
    {
        if (m_callbacks.boldness_changed)
            m_callbacks.boldness_changed(value);
    };
    // m_boldness->set_tooltip(_u8L("Tiny / Wide glyphs"));

    add_row_with_slider(
        m_advanced_panel,
        &m_skew_ratio,
        _u8L("Skew ratio"),
        std::string(),
        _u8L("Undo letter's skew")
    );
    m_skew_ratio->callbacks().value_changed = [this](double value)
    {
        if (m_callbacks.skew_ratio_changed)
            m_callbacks.skew_ratio_changed(value);
    };
    m_skew_ratio->set_begin_value(-2);
    m_skew_ratio->set_end_value(2);
    m_skew_ratio->set_step(0.01);
    // m_skew_ratio->set_tooltip(_u8L("Italic strength ratio");

    m_surface_distance_row = add_row_with_slider(
        m_advanced_panel,
        &m_surface_distance,
        _u8L("From surface"),
        _u8L("mm"),
        _u8L("Undo translation")
    );
    m_surface_distance->set_begin_value(-2.);
    m_surface_distance->set_end_value(2.);
    m_surface_distance->set_step(SURFACE_DISTANCE_STEP);
    m_surface_distance->callbacks().value_changed = [this](double value)
    {
        if (m_use_inches)
            value *= INCH_TO_MM;
        if (m_callbacks.surface_distance_changed)
            m_callbacks.surface_distance_changed(value);
    };
    // m_surface_distance->set_tooltip( _u8L("Distance of the center of the text to the model surface.");

    Item* row = add_row_with_slider(
        m_advanced_panel,
        &m_rotation,
        _u8L("Rotation"),
        _u8L("°"),
        _u8L("Undo rotation")
    );
    m_rotation->callbacks().value_changed = [this](double value)
    {
        if (!m_use_radians)
            value *= DEG_TO_RAD;
        if (m_callbacks.rotation_changed)
            m_callbacks.rotation_changed(value);
    };
    // m_rotation->set_tooltip(_u8L("Rotate text Clock-wise.");
    m_lock_offset_btn = row->emplace_back<LayoutButton>(
        "",
        Render::Icon::Lock
    ); // Note: for tooltip need externaly set value
    m_lock_offset_btn->set_self_align(YGAlignCenter);
    m_lock_offset_btn->callbacks().checked_changed = [this](bool checked)
    {
        if (m_callbacks.unlock_rotation)
            m_callbacks.unlock_rotation(checked);
        m_lock_offset_btn->set_icon(checked ? Render::Icon::Unlock : Render::Icon::Lock);
        m_lock_offset_btn->set_tooltip(
            checked ?
                _u8L("Lock the text's rotation when moving text along the object's surface.") :
                _u8L("Unlock the text's rotation when moving text along the object's surface.")
        );
    };
    m_lock_offset_btn->set_checkable(false); // initialize icon and tooltip(hover message)
    m_lock_offset_btn->set_checkable(true);

    m_set_on_face_camera_btn =
        m_advanced_panel->emplace_back<LayoutButton>(_u8L("Set text to face camera"));
    m_set_on_face_camera_btn->callbacks().action = [this]()
    {
        if (m_callbacks.set_on_face_camera)
            m_callbacks.set_on_face_camera();
    };
}

namespace {
std::vector<std::string> get_operation_names()
{
    // NOTE: odred must match to function to_type
    return {
        _u8L("Join with object"), // index 0
        _u8L("Cut from object"), // 1
        _u8L("Modify object") // 2
    };
}

Domain::ModelVolumeType to_type(size_t operation_index)
{
    switch (operation_index) {
    case 0:
        return Domain::ModelVolumeType::MODEL_PART;
    case 1:
        return Domain::ModelVolumeType::NEGATIVE_VOLUME;
    case 2:
        return Domain::ModelVolumeType::PARAMETER_MODIFIER;
    }
    // should not appear
    return Domain::ModelVolumeType::MODEL_PART;
}

size_t to_operation_index(Domain::ModelVolumeType type)
{
    switch (type) {
    case Domain::ModelVolumeType::MODEL_PART:
        return 0;
    case Domain::ModelVolumeType::NEGATIVE_VOLUME:
        return 1;
    case Domain::ModelVolumeType::PARAMETER_MODIFIER:
        return 2;
    default:
        return 0; // should not appear
    }
}
} // namespace

void TextDialog::add_part_specific_panel()
{
    m_part_specific_panel =
        add_non_shrinked_wrap(content(), Orientation::Vertical, content()->gap());
    add_separator(m_part_specific_panel);

    add_row_with_combo_box(_u8L("Operation"), m_part_specific_panel, &m_operation);
    m_operation->set_items(get_operation_names());
    m_operation->callbacks().selection_changed = [this](int index)
    {
        if (m_callbacks.operation_selection_changed)
            m_callbacks.operation_selection_changed(to_type(index));
    };

    m_part_specific_panel->set_visible(false);
}

void TextDialog::set_operation(Domain::ModelVolumeType type)
{
    m_operation->set_current_index(to_operation_index(type));
}

void TextDialog::show_part_specific_panel(bool show)
{
    m_part_specific_panel->set_visible(show);
}

void TextDialog::update_units(bool use_inches)
{
    if (m_use_inches == use_inches)
        return; // already setted
    m_use_inches = use_inches;

    for (Text* unit : m_units) {
        unit->set_text(use_inches ? _u8L("in") : _u8L("mm"));
    }
    // update limits
    if (use_inches) {
        set_spin_limits(m_height, .005, 4., .005, .05);
        set_spin_limits(m_depth, .005, 4., .005, .05);
        set_limit_step(m_char_gap, .2, .005);
        set_limit_step(m_line_gap, .2, .005);
        set_limit_step(m_boldness, .2, .005);
    } else {
        set_spin_limits(m_height, .1, 100., .1, 1.);
        set_spin_limits(m_depth, .1, 100., .1, 1.);
        set_limit_step(m_char_gap, 5., .1);
        set_limit_step(m_line_gap, 5., .1);
        set_limit_step(m_boldness, 5., .1);
    }
}

void TextDialog::update_angle(bool use_radians)
{
    if (m_use_radians == use_radians)
        return; // already setted
    m_use_radians = use_radians;

    // m_angle_unit->set_text(use_radians ? _u8L("rad") : _u8L("°"));
    if (use_radians) {
        set_limit_step(m_rotation, M_PI, .02);
    } else {
        set_limit_step(m_rotation, 180., 1.);
    }
}

void TextDialog::set_editor(const std::string& text)
{
    m_editor->set_text(text);
}

void TextDialog::set_presets(
    const std::vector<std::string>& presets,
    int selected_preset_id,
    const std::string& temporary_preset
)
{
    m_preset->set_items(presets);
    m_preset->set_current_index(selected_preset_id);
    const bool stored =
        selected_preset_id >= 0 && selected_preset_id < static_cast<int>(presets.size());
    // No stored preset is selected for a text with its own preset, e.g. of a project from another
    // profile. Any stored preset can still be selected.
    m_shown_preset_index = m_preset->current_index();
    if (stored)
        m_shown_preset_label.clear();
    else if (temporary_preset.empty())
        m_shown_preset_label = _u8L("Custom");
    else if (std::find(presets.begin(), presets.end(), temporary_preset) != presets.end())
        // The preset of the text has the name of a stored preset without using it, e.g. because the
        // font of the stored preset does not open. It is told apart from the stored preset, also when
        // a long name is clipped.
        m_shown_preset_label = fmt::format(fmt::runtime(_u8L("Custom: {}")), temporary_preset);
    else
        m_shown_preset_label = temporary_preset;
    m_preset->set_override_label(m_shown_preset_label);
}

void TextDialog::set_fonts(const Domain::FontList& fonts)
{
    m_fonts = fonts;
    m_unlisted_font.reset();
    set_font_items();
}

void TextDialog::set_font_items()
{
    std::vector<std::string> names;
    names.reserve(m_fonts.size() + 1);
    if (m_unlisted_font.has_value())
        names.push_back(m_unlisted_font->name);
    for (const Domain::FontDescriptor& font : m_fonts) {
        names.push_back(font.name);
    }
    m_font->set_items(names);
}

int TextDialog::font_item_index(size_t font_index) const
{
    return static_cast<int>(font_index) + (m_unlisted_font.has_value() ? 1 : 0);
}

const Domain::FontDescriptor* TextDialog::font_of_item(int item_index) const
{
    if (item_index < 0)
        return nullptr;
    if (m_unlisted_font.has_value()) {
        if (item_index == 0)
            return &*m_unlisted_font;
        --item_index;
    }
    if (static_cast<size_t>(item_index) >= m_fonts.size())
        return nullptr;
    return &m_fonts[item_index];
}

bool TextDialog::font_is_unlisted(const Domain::FontDescriptor& font) const
{
    return m_unlisted_font.has_value()
        && m_unlisted_font->path == font.path
        && m_unlisted_font->type == font.type;
}

namespace {
std::string get_first_word(const std::string& sentence)
{
    // Find the position of the first space character.
    // std::string::npos is returned if no space is found.
    size_t spacePos = sentence.find(' ');

    if (spacePos == std::string::npos) {
        // If no space is found, the entire string is the first word.
        return sentence;
    }
    // Space is found, return the substring from the beginning
    // up to the position of the space.
    return sentence.substr(0, spacePos);
}

bool starts_with(const std::string& sentence, const std::string& word)
{
    return sentence.rfind(word, 0) == 0; // pos=0 limits the search to the prefix
}
} // namespace

std::optional<TextDialog::FontFamily> TextDialog::font_family(const Domain::FontDescriptor& font
) const
{
    if (m_fonts.empty() || font.type != m_fonts.front().type)
        return std::nullopt; // not current type
    auto font_it = std::find_if(
        m_fonts.begin(),
        m_fonts.end(),
        [&font](const Domain::FontDescriptor& f) { return f.path == font.path; }
    );
    if (font_it == m_fonts.end())
        return std::nullopt; // not in known font but from same Operating system

    std::string name    = get_first_word(font_it->name);
    auto start_style_it = font_it;
    while (start_style_it != m_fonts.begin() && starts_with((--start_style_it)->name, name))
        ;
    if (start_style_it != m_fonts.begin() || !starts_with(start_style_it->name, name))
        ++start_style_it;

    auto end_style_it = font_it + 1;
    while (end_style_it != m_fonts.end() && starts_with(end_style_it->name, name)) {
        ++end_style_it;
    }
    return FontFamily{
        .name  = name,
        .begin = static_cast<size_t>(start_style_it - m_fonts.begin()),
        .font  = static_cast<size_t>(font_it - m_fonts.begin()),
        .end   = static_cast<size_t>(end_style_it - m_fonts.begin())
    };
}

void TextDialog::set_font(const Domain::FontDescriptor& font, bool set_as_default, bool is_loaded)
{
    if (set_as_default)
        m_default_font = font;

    const std::optional<FontFamily> family = font_family(font);
    if (!family.has_value()) {
        if (is_loaded) {
            // The font is open, e.g. a font file: show its name and keep the settings editable.
            if (!font_is_unlisted(font)) {
                m_unlisted_font = font;
                set_font_items();
            }
            m_font->set_current_index(0);
            m_style->set_items({_u8L("Regular")});
            m_style->set_current_index(0);
            set_enable_all_except_font(true);
        } else {
            m_font->set_current_index(0);
            set_enable_all_except_font(false);
            m_style->set_items({_u8L("Not available")});
            m_style->set_current_index(0);
        }
        update_font_defaults(std::nullopt);
        return;
    }

    m_font->set_current_index(font_item_index(family->begin));

    std::vector<std::string> style_names;
    style_names.reserve(family->end - family->begin);
    for (size_t i = family->begin; i != family->end; ++i) {
        const std::string& style_name = m_fonts[i].name;
        if (style_name.size() <= family->name.size()) {
            style_names.push_back(_u8L("Regular"));
        } else {
            style_names.push_back(style_name.substr(family->name.size() + 1));
        }
    }

    m_style->set_items(style_names);
    m_style->set_current_index(static_cast<int>(family->font - family->begin));
    update_font_defaults(family);
    // known font
    set_enable_all_except_font(true);
}

void TextDialog::set_font(
    const Domain::FontDescriptor& font,
    const Domain::FontDescriptor& default_font,
    bool is_loaded
)
{
    m_default_font = default_font;
    if (!font_family(default_font).has_value()
        && !font_is_unlisted(default_font)
        && font_family(font).has_value())
    {
        m_unlisted_font = default_font;
        set_font_items();
    }
    set_font(font, false, is_loaded);
}

void TextDialog::update_font_defaults(const std::optional<FontFamily>& family)
{
    // Without a font to revert to, there is nothing to revert.
    int font_default  = m_font->current_index();
    int style_default = m_style->current_index();
    if (m_default_font.has_value()) {
        if (font_is_unlisted(*m_default_font)) {
            font_default = 0;
        } else if (const std::optional<FontFamily> default_family = font_family(*m_default_font)) {
            font_default = font_item_index(default_family->begin);
            // A style of an other font is reverted with the font.
            if (family.has_value() && family->begin == default_family->begin)
                style_default = static_cast<int>(default_family->font - default_family->begin);
        }
    }
    m_font->set_default(font_default);
    m_style->set_default(style_default);
}

namespace {
void
set_value(InputTextWithSpin* spin, double value_in_mm, double default_value_in_mm, bool use_inches)
{
    if (use_inches) { // convert values to inches
        value_in_mm *= MM_TO_INCH;
        default_value_in_mm *= MM_TO_INCH;
    }
    spin->set_text(fmt::format("{:.5g}", value_in_mm));
    spin->set_default(default_value_in_mm);
}
} // namespace

void TextDialog::set_text_height(double height_in_mm, double default_height)
{
    set_value(m_height, height_in_mm, default_height, m_use_inches);
}

void TextDialog::set_depth(double depth_in_mm, double default_depth)
{
    set_value(m_depth, depth_in_mm, default_depth, m_use_inches);
}

void TextDialog::set_use_surface(bool checked, bool default_checked)
{
    m_use_surface->set_checked(checked);
    m_use_surface->set_default(default_checked);
}

void TextDialog::set_per_glyph(bool checked, bool default_checked)
{
    m_per_glyph->set_checked(checked);
    m_per_glyph->set_default(default_checked);
}

void TextDialog::set_align(
    const Domain::FontProp::Align& align,
    const Domain::FontProp::Align& align_default
)
{
    m_align->set_align(align);
    m_align->set_default(align_default);
}

namespace {
void set_value(SliderWithInput* slider, double value, double default_value, bool use_inches)
{
    if (use_inches) {
        slider->set_value(value * MM_TO_INCH);
        slider->set_default(default_value * MM_TO_INCH);
    } else {
        slider->set_value(value);
        slider->set_default(default_value);
    }
}
} // namespace

void TextDialog::set_char_gap(double char_gap_in_mm, double default_char_gap_in_mm)
{
    set_value(m_char_gap, char_gap_in_mm, default_char_gap_in_mm, m_use_inches);
}

void TextDialog::set_line_gap(double line_gap_in_mm, double default_line_gap_in_mm)
{
    set_value(m_line_gap, line_gap_in_mm, default_line_gap_in_mm, m_use_inches);
}

void TextDialog::set_boldness(double boldness_in_mm, double default_boldness_in_mm)
{
    set_value(m_boldness, boldness_in_mm, default_boldness_in_mm, m_use_inches);
}

void TextDialog::set_skew_ratio(double value, double default_value)
{
    set_value(m_skew_ratio, value, default_value, false); // unit less value
}

void TextDialog::set_surface_distance(
    double maximal_value_in_mm,
    double surface_distance_in_mm,
    double default_surface_distance_in_mm
)
{
    if (m_use_inches) {
        maximal_value_in_mm *= MM_TO_INCH;
    }

    // use N steps from zero to be able set to zero
    maximal_value_in_mm =
        std::ceil(maximal_value_in_mm / SURFACE_DISTANCE_STEP) * SURFACE_DISTANCE_STEP;

    m_surface_distance->set_begin_value(-maximal_value_in_mm);
    m_surface_distance->set_end_value(maximal_value_in_mm);
    set_value(
        m_surface_distance,
        surface_distance_in_mm,
        default_surface_distance_in_mm,
        m_use_inches
    );
}

void TextDialog::set_rotation(
    const std::optional<float>& angle_in_rad,
    const std::optional<float>& default_angle_in_rad
)
{
    double v = angle_in_rad.value_or(0.);
    double d = default_angle_in_rad.value_or(0.);
    if (!m_use_radians) {
        v *= RAD_TO_DEG;
        d *= RAD_TO_DEG;
    }
    set_value(m_rotation, v, d, false); // unit already converted
}

void TextDialog::set_rotation_lock(bool lock)
{
    m_lock_offset_btn->set_checked(lock);
}

namespace {
bool contains(const Item& item, const Item* searched)
{
    for (const Item* child : item.items())
        if (child != nullptr && (child == searched || contains(*child, searched)))
            return true;
    return false;
}

// Enables the descendants of the item, except the kept one, which stays selectable: an item is
// disabled with its parent.
void set_enabled_except(Item& item, const Item* kept, bool enable)
{
    for (Item* child : item.items()) {
        if (child == nullptr || child == kept)
            continue;
        if (contains(*child, kept))
            set_enabled_except(*child, kept, enable);
        else
            child->set_enabled(enable);
    }
}
} // namespace

void TextDialog::set_enable_all_except_font(bool enable)
{
    set_enabled_except(*content(), m_font_row, enable);
}

void TextDialog::set_enable_use_surface(bool enable)
{
    m_use_surface_row->set_enabled(enable);
}

void TextDialog::set_enable_per_glyph(bool enable)
{
    m_per_glyph_row->set_enabled(enable);
}

void TextDialog::set_enable_line_gap(bool enable)
{
    m_line_gap_row->set_enabled(enable);
}

void TextDialog::set_enable_surface_distance(bool enable)
{
    m_surface_distance_row->set_enabled(enable);
}

void TextDialog::set_warning(const std::string& warning)
{
    m_editor_warning->set_visible(!warning.empty());
    m_editor_warning->set_tooltip(warning);
}

} // namespace Slic3r::App::Plater
