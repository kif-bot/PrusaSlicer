#include "Slic3r/App/Config/ConfigItemPostProcessors.hpp"

#include "Slic3r/App/Lua/PluginDialog.hpp"
#include "Slic3r/App/Lua/PostProcessPlanResolver.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/ToggleButton.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

std::shared_ptr<const Lua::PostProcessPlanResolver> ConfigItemPostProcessors::s_resolver;

namespace {

const Lua::PostProcessPlanResolver&
resolver_or_empty(const std::shared_ptr<const Lua::PostProcessPlanResolver>& resolver)
{
    // Without the plugins every entry is not installed.
    static const Lua::PostProcessPlanResolver empty{};
    return resolver ? *resolver : empty;
}

const Domain::Preset::HwPrinterConfig& empty_hw_config()
{
    static const Domain::Preset::HwPrinterConfig empty{};
    return empty;
}

LayoutButton* emplace_icon_button(Item* parent, Render::Icon icon, const std::string& tooltip)
{
    LayoutButton* button = parent->emplace_back<LayoutButton>(std::string{}, icon, tooltip);
    // Without a size the icon of a button without a label has no room.
    button->set_width(24_fpx);
    button->set_height(24_fpx);
    button->set_content_padding(3_fpx);
    button->set_background_color(Platform::Color::ButtonTransparent);
    button->set_self_align(YGAlign::YGAlignCenter);
    return button;
}

} // namespace

ConfigItemPostProcessors::ConfigItemPostProcessors(
    size_t index,
    const Domain::ConfigItem& data,
    Biz::IConfigBoxSetter& cb_setter,
    std::vector<size_t> cbi_index
) :
    ConfigItemControl(index, data, cb_setter, cbi_index),
    m_list(
        data.def().name == "printer_post_processors" ?
            Domain::PostProcessorList::Printer :
            Domain::PostProcessorList::Print
    )
{
    set_orientation(Orientation::Vertical);
    set_gap(5);

    m_rows_item = emplace_back<Item>();
    m_rows_item->set_orientation(Orientation::Vertical);
    m_rows_item->set_gap(5);

    m_empty_text = emplace_back<Text>(Biz::_u8L("No G-code post-processors."));
    m_empty_text->set_text_color(
        m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled)
    );

    Item* add_row = emplace_back<Item>();
    add_row->set_orientation(Orientation::Horizontal);
    add_row->set_gap(5);
    m_add_combo = add_row->emplace_back<ComboBox>("PostProcessorAddCombo");
    m_add_combo->set_flex_grow(1);
    m_add_button = add_row->emplace_back<LayoutButton>(
        Biz::_u8L("Add"),
        Render::Icon::Plus,
        Biz::_u8L("Add the selected G-code post-processor at the end of the list")
    );
    m_add_button->callbacks().action = [this]
    {
        const int selected = m_add_combo->current_index();
        if (selected >= 0 && static_cast<std::size_t>(selected) < m_addable.size()) {
            set_values(Lua::add_post_processor(values(), m_addable[selected]));
        }
    };
    m_none_addable_text = emplace_back<Text>(
        Biz::_u8L("No installed G-code post-processor can run on this printer.")
    );
    m_none_addable_text->set_wrap_mode(Text::WrapMode::Wrap);
    m_none_addable_text->set_text_color(
        m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled)
    );

    m_dialog = emplace_back<Lua::PluginDialog>(
        [this](const Lua::PluginMeta&, const Lua::PluginParamValueMap& dialog_values)
        {
            if (!m_dialog_post_processor) {
                return;
            }
            auto result = Lua::set_post_processor_params(
                values(),
                m_dialog_index,
                dialog_values,
                *m_dialog_post_processor
            );
            if (!result) {
                SPDLOG_WARN(
                    "The parameters of the post-processor were not set: {}",
                    result.error()
                );
                return;
            }
            set_values(std::move(*result));
        },
        // An entry cannot store a font (spec E06, 6.2).
        [] { return std::pair<Domain::FontList, std::string>{}; }
    );
    m_dialog->set_confirm_label(Biz::_u8L("Apply"));
    m_dialog->attach_to_center();

    on_data_update();
}

ConfigItemPostProcessors::~ConfigItemPostProcessors() = default;

void ConfigItemPostProcessors::set_post_process_plan_resolver(
    std::shared_ptr<const Lua::PostProcessPlanResolver> resolver
)
{
    s_resolver = std::move(resolver);
}

void ConfigItemPostProcessors::render(const Yoga::Vec2f& pos, const Yoga::Vec2f& size)
{
    // The plugins may have been rescanned or the printer changed since the rows were made.
    if (m_inputs != current_inputs()) {
        rebuild();
    }
    Item::render(pos, size);
}

void ConfigItemPostProcessors::on_data_update()
{
    rebuild();
}

ConfigItemPostProcessors::Inputs ConfigItemPostProcessors::current_inputs() const
{
    Inputs inputs;
    if (s_resolver) {
        inputs.resolver_revision = s_resolver->revision();
    }
    if (Biz::ProjectInteractor* projects = project_interactor()) {
        inputs.printer_id = projects->selected_config_container().selected_preset().hw_config.id;
    }
    return inputs;
}

std::vector<std::string> ConfigItemPostProcessors::values() const
{
    return m_state->value().get<std::vector<std::string>>();
}

void ConfigItemPostProcessors::set_values(std::vector<std::string> values)
{
    set_item_value(Domain::ConfigValue{std::move(values)});
}

void ConfigItemPostProcessors::rebuild()
{
    m_inputs = current_inputs();

    const Lua::PostProcessPlanResolver& resolver{resolver_or_empty(s_resolver)};
    Biz::ProjectInteractor* projects                 = project_interactor();
    const Domain::Preset::HwPrinterConfig& hw_config = projects != nullptr ?
        projects->selected_config_container().selected_preset().hw_config :
        empty_hw_config();

    m_rows    = Lua::post_processor_list_rows(m_list, values(), resolver, hw_config);
    m_addable = Lua::addable_post_processors(resolver, hw_config);

    // A button of a row may be the caller: the old rows go after the frame.
    for (Item* row : m_row_items) {
        row->set_visible(false);
        m_rows_item->remove_later(row);
    }
    m_row_items.clear();
    for (std::size_t index = 0; index < m_rows.size(); ++index) {
        emplace_row(index, m_rows.size(), m_rows[index]);
    }
    m_empty_text->set_visible(m_rows.empty());

    std::vector<std::string> titles;
    titles.reserve(m_addable.size());
    for (const Lua::InstalledPostProcessor& post_processor : m_addable) {
        titles.push_back(post_processor.title);
    }
    const int selected = m_add_combo->current_index();
    m_add_combo->set_items(titles);
    m_add_combo->set_current_index(
        selected >= 0 && static_cast<std::size_t>(selected) < titles.size() ? selected : 0
    );
    m_add_combo->set_visible(!m_addable.empty());
    m_add_button->set_visible(!m_addable.empty());
    m_none_addable_text->set_visible(m_addable.empty());
}

void ConfigItemPostProcessors::
    emplace_row(std::size_t index, std::size_t count, const Lua::PostProcessorListRow& row)
{
    Item* row_item = m_rows_item->emplace_back<Item>();
    m_row_items.push_back(row_item);
    row_item->set_orientation(Orientation::Vertical);
    row_item->set_gap(2);

    Item* line = row_item->emplace_back<Item>();
    line->set_orientation(Orientation::Horizontal);
    line->set_gap(5);

    const std::string title = row.title.empty() ? Biz::_u8L("Invalid entry") : row.title;
    std::string tooltip;
    if (row.entry) {
        tooltip = row.entry->version.empty() ?
            row.entry->plugin :
            fmt::format("{} {}", row.entry->plugin, row.entry->version);
    }
    ToggleButton* enabled = line->emplace_back<ToggleButton>(title, tooltip);
    enabled->set_checkable(false);
    enabled->set_checked(row.enabled);
    enabled->set_flex_grow(1);
    // An invalid entry can only be removed (D20).
    enabled->set_enabled(row.entry.has_value());
    enabled->callbacks().action = [this, index, enable{!row.enabled}]
    {
        auto result = Lua::set_post_processor_enabled(values(), index, enable);
        if (!result) {
            SPDLOG_WARN("The post-processor entry was not changed: {}", result.error());
            return;
        }
        set_values(std::move(*result));
    };

    if (row.entry && row.installed && !Lua::post_processor_dialog_params(*row.installed).empty()) {
        LayoutButton* edit =
            emplace_icon_button(line, Render::Icon::Cog, Biz::_u8L("Edit the parameters"));
        edit->callbacks().action = [this, index] { edit_params(index); };
    }

    LayoutButton* up = emplace_icon_button(line, Render::Icon::CaretUp, Biz::_u8L("Run earlier"));
    up->set_enabled(row.entry && index > 0);
    up->callbacks().action = [this, index]
    { set_values(Lua::move_post_processor(values(), index, true)); };

    LayoutButton* down = emplace_icon_button(line, Render::Icon::CaretDown, Biz::_u8L("Run later"));
    down->set_enabled(row.entry && index + 1 < count);
    down->callbacks().action = [this, index]
    { set_values(Lua::move_post_processor(values(), index, false)); };

    LayoutButton* remove = emplace_icon_button(line, Render::Icon::Minus, Biz::_u8L("Remove"));
    remove->callbacks().action = [this, index]
    { set_values(Lua::remove_post_processor(values(), index)); };

    if (row.problem) {
        Text* problem = row_item->emplace_back<Text>(row.problem_message);
        problem->set_wrap_mode(Text::WrapMode::Wrap);
        // An enabled entry with a problem stops the slicing; a disabled one does not run.
        problem->set_text_color(
            row.enabled ?
                m_theme->color_imgui(Platform::Color::Error) :
                m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled)
        );
    }
    for (const std::string& warning : row.warnings) {
        Text* text = row_item->emplace_back<Text>(warning);
        text->set_wrap_mode(Text::WrapMode::Wrap);
        text->set_text_color(m_theme->color_imgui(Platform::Color::Warning));
    }
}

void ConfigItemPostProcessors::edit_params(std::size_t index)
{
    if (index >= m_rows.size() || !m_rows[index].entry || !m_rows[index].installed) {
        return;
    }
    const Lua::PostProcessorListRow& row{m_rows[index]};
    m_dialog_index          = index;
    m_dialog_post_processor = row.installed;

    Lua::PluginMeta meta;
    meta.id     = row.installed->id;
    meta.type   = Lua::PluginType::GCodePostProcessor;
    meta.title  = row.installed->title;
    meta.params = Lua::post_processor_dialog_params(*row.installed);
    m_dialog->show_plugin(meta, Lua::post_processor_dialog_values(*row.entry, *row.installed));
}

} // namespace Slic3r::App
