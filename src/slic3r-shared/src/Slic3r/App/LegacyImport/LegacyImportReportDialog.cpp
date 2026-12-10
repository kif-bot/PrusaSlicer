#include "Slic3r/App/LegacyImport/LegacyImportReportDialog.hpp"

#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Theme.hpp"
#include "Slic3r/App/Wildcards.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/ScrollArea.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/ToggleButton.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"

#include <imgui/imgui.h>

#include <optional>
#include <utility>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App::LegacyImport {

namespace {

constexpr Unit DIALOG_WIDTH = 760_fpx;
constexpr Unit LIST_HEIGHT  = 420_fpx;
// The space kept free for the scroll bar on the right of the list (the scroll bar with its
// margins), so that the wrapped text is not cut by it.
constexpr Unit SCROLLBAR_WIDTH = 16_fpx;

ImColor dim_text_color(const Theme* theme)
{
    return theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled);
}

Text* add_wrapped_text(
    Item* parent,
    const std::string& text,
    Render::ImguiFontType font = Render::ImguiFontType::Regular
)
{
    Text* item = parent->emplace_back<Text>(text, font);
    item->set_wrap_mode(Text::WrapMode::Wrap);
    item->set_flex_shrink(0);
    return item;
}

} // namespace

LegacyImportReportDialog::
    LegacyImportReportDialog(LegacyImportReportModel model, Done done, Navigator& navigator) :
    // TRN Title of the report dialog of an import of presets of PrusaSlicer 2.9.
    Dialog({Biz::_u8L("Import from PrusaSlicer 2.9")}, "LegacyImportReportDialog"),
    m_model(std::move(model)),
    m_done(std::move(done)),
    m_navigator(navigator)
{
    const bool plan = m_model.mode() == LegacyImportReportModel::Mode::Plan;

    content_item()->set_modal(true);
    set_movable(true);
    content_item()->set_width(DIALOG_WIDTH);

    content()->set_orientation(Orientation::Vertical);
    content()->set_gap(5_fpx);

    add_wrapped_text(content(), m_model.summary(), Render::ImguiFontType::Bold);

    // TRN Checkbox of the report dialog of an import of presets of PrusaSlicer 2.9.
    m_only_problems = content()->emplace_back<ToggleButton>(Biz::_u8L("Only problems"));
    m_only_problems->set_direction(YGDirectionLTR);
    m_only_problems->set_self_align(YGAlignFlexStart);
    m_only_problems->callbacks().action = [this]
    {
        m_model.set_only_problems(m_only_problems->checked());
        update_rows();
    };

    add_separator();

    ScrollArea* scroll_area = content()->emplace_back<ScrollArea>();
    scroll_area->set_orientation(Orientation::Vertical);
    scroll_area->set_height(LIST_HEIGHT);
    scroll_area->set_gap(8_fpx);
    scroll_area->set_padding(Paddings{0_fpx, 0_fpx, SCROLLBAR_WIDTH, 0_fpx});

    // In the list, so that a long list of printers keeps the buttons below in the dialog.
    if (const std::string hint = m_model.password_hint(); !hint.empty()) {
        Text* hint_text = add_wrapped_text(scroll_area, hint);
        hint_text->set_text_color(m_theme->color_imgui(Platform::Color::Warning));
    }

    for (const LegacyImportReportModel::Row& row : m_model.rows()) {
        Item* row_item = scroll_area->emplace_back<Item>();
        row_item->set_orientation(Orientation::Vertical);
        row_item->set_flex_shrink(0);
        row_item->set_gap(2_fpx);

        Text* header = add_wrapped_text(
            row_item,
            row.kind + ": " + row.title + " · " + row.outcome,
            Render::ImguiFontType::Bold
        );
        if (row.problem) {
            header->set_text_color(m_theme->color_imgui(Platform::Color::Warning));
        }
        if (!row.reason.empty()) {
            add_wrapped_text(row_item, row.reason);
        }
        if (!row.details.empty()) {
            // The details are indented by the padding of their container.
            Item* details = row_item->emplace_back<Item>();
            details->set_orientation(Orientation::Vertical);
            details->set_flex_shrink(0);
            details->set_padding({12_fpx, 0_fpx, 0_fpx, 0_fpx});
            details->set_gap(2_fpx);
            for (const std::string& detail : row.details) {
                add_wrapped_text(details, detail)->set_text_color(dim_text_color(m_theme));
            }
        }
        m_rows.push_back(row_item);
    }

    add_separator();

    Item* controls = content()->emplace_back<Item>();
    controls->set_orientation(Orientation::Horizontal);
    controls->set_padding(5_fpx);
    controls->set_gap(5_fpx);

    Item* spacer = controls->emplace_back<Item>();
    spacer->set_flex_grow(1);

    // TRN Button of the report dialog of an import of presets of PrusaSlicer 2.9.
    LayoutButton* save_button = controls->emplace_back<LayoutButton>(Biz::_u8L("Save report..."));
    save_button->callbacks().action = [this] { save_report_with_dialog(m_model.report_text()); };

    // TRN Button of the report dialog of an import of presets of PrusaSlicer 2.9: copies the report to the clipboard.
    LayoutButton* copy_button       = controls->emplace_back<LayoutButton>(Biz::_u8L("Copy"));
    copy_button->callbacks().action = [this]
    { ImGui::SetClipboardText(m_model.report_text().c_str()); };

    if (plan) {
        LayoutButton* cancel_button = controls->emplace_back<LayoutButton>(Biz::_u8L("Cancel"));
        cancel_button->callbacks().action = [this] { close_action(); };

        // TRN Button of the report dialog of an import of presets of PrusaSlicer 2.9: writes the presets.
        LayoutButton* import_button = controls->emplace_back<LayoutButton>(Biz::_u8L("Import"));
        import_button->set_background_color(Platform::Color::AccentPrimary);
        import_button->set_label_font_type(Render::ImguiFontType::Bold);
        import_button->set_enabled(m_model.can_import());
        import_button->callbacks().action = [this] { answer(true); };
    } else {
        LayoutButton* close_button = controls->emplace_back<LayoutButton>(Biz::_u8L("Close"));
        close_button->set_background_color(Platform::Color::AccentPrimary);
        close_button->set_label_font_type(Render::ImguiFontType::Bold);
        close_button->callbacks().action = [this] { close_action(); };
    }

    update_rows();
}

LegacyImportReportDialog::~LegacyImportReportDialog()
{
    if (m_done) {
        Done done = std::move(m_done);
        m_done    = nullptr;
        done(false);
    }
}

void LegacyImportReportDialog::close_action()
{
    answer(false);
}

void LegacyImportReportDialog::update_rows()
{
    for (std::size_t index = 0; index < m_rows.size(); ++index) {
        m_rows[index]->set_visible(m_model.row_visible(index));
    }
}

void LegacyImportReportDialog::answer(bool import)
{
    if (!m_done) {
        return;
    }
    Done done = std::move(m_done);
    m_done    = nullptr;
    m_navigator.set_modal_dialog(ModalDialog::None);
    done(import);
}

void save_report_with_dialog(const std::string& report)
{
    IDialogManager& dialog_manager = AppServices::instance().dialog_manager();
    dialog_manager.show_file_dialog(
        FileDialogType::Save,
        // TRN Title of the file dialog that saves the report of an import of presets of PrusaSlicer 2.9.
        Biz::_u8L("Save the import report"),
        {},
        // TRN Default file name of the report of an import of presets of PrusaSlicer 2.9.
        Biz::_u8L("PrusaSlicer 2.9 import report") + ".txt",
        Wildcards::generate_wildcards(Wildcards::TypeFlag::Txt),
        [report](bool result, const std::vector<boost::filesystem::path>& file_paths)
        {
            if (!result || file_paths.empty()) {
                return;
            }
            if (const std::optional<std::string> error =
                    write_report_file(file_paths.front(), report))
            {
                AppServices::instance().dialog_manager().show_error_dialog(*error);
            }
        }
    );
}

} // namespace Slic3r::App::LegacyImport
