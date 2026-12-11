#include <algorithm>
#include <tuple>
#include <utility>

#include "Slic3r/App/Lua/PluginDialog.hpp"

#include "Slic3r/App/Imgui/DoubleSlider.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/InputTextField.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/ToggleButton.hpp"
#include "Slic3r/App/Yoga/Validator.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Log.hpp"

#include <fmt/format.h>

namespace Slic3r::App::Lua {

std::string Details::number_text(const double value)
{
    // The shortest text which reads back as the same value, e.g. 1e-07.
    return fmt::format("{}", value);
}

namespace {

class StringControl : public Details::IParamControl
{
public:
    StringControl(const PluginParamDef& param_def, std::optional<PluginParamValue> init_value) :
        m_param_def(param_def), m_init_value(std::move(init_value))
    {}

    PluginParamValue value() const override
    {
        return m_textfield->text();
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        std::string val;
        // A value of another type shows the default, e.g. from a parameter declared differently.
        if (const std::string*
                init{m_init_value ? std::get_if<std::string>(&*m_init_value) : nullptr})
        {
            val = *init;
        } else {
            val = std::visit(
                []<typename T>(const T& val) -> std::string
                {
                    if constexpr (std::is_same_v<T, std::string>) {
                        return val;
                    }
                    return "";
                },
                m_param_def.default_value.value_or("")
            );
        }
        m_textfield = parent.emplace_back<Yoga::InputTextField>();
        m_textfield->set_text(val);
        return *m_textfield;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<PluginParamValue> m_init_value;
    Yoga::InputTextField* m_textfield{nullptr};
};

class BoolControl : public Details::IParamControl
{
public:
    BoolControl(const PluginParamDef& param_def, std::optional<PluginParamValue> init_value) :
        m_param_def(param_def),
        m_init_value(std::move(init_value))
    {}

    PluginParamValue value() const override
    {
        return m_toggle_button->checked();
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        m_toggle_button = parent.emplace_back<Yoga::ToggleButton>(m_param_def.label);
        bool val{false};
        if (const bool* init{m_init_value ? std::get_if<bool>(&*m_init_value) : nullptr}) {
            val = *init;
        } else {
            val = std::visit(
                []<typename T>(const T& val) -> bool
                {
                    if constexpr (std::is_same_v<T, bool>) {
                        return val;
                    }
                    return false;
                },
                m_param_def.default_value.value_or(false)
            );
        }
        m_toggle_button->set_checked(val);
        return *m_toggle_button;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<PluginParamValue> m_init_value;
    Yoga::ToggleButton* m_toggle_button{nullptr};
};

template <typename ValidatorType, typename NumType>
class NumberControl : public Details::IParamControl
{
public:
    NumberControl(
        const PluginParamDef& param_def,
        std::optional<PluginParamValue> init_value
    ) :
        m_param_def(param_def),
        m_init_value(std::move(init_value))
    {}

    PluginParamValue value() const override
    {
        // An unchanged field gives the value it was opened with, which its text may round.
        if (m_init_number && m_textfield->text() == m_init_text) {
            return *m_init_number;
        }
        return static_cast<ValidatorType*>(m_textfield->validator())->value();
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        m_init_number = number(m_init_value);
        if (!m_init_number) {
            m_init_number = number(m_param_def.default_value);
        }
        std::string s_val{"0"};
        if (m_init_number) {
            if constexpr (std::is_floating_point_v<NumType>) {
                s_val = Details::number_text(*m_init_number);
            } else {
                s_val = std::to_string(*m_init_number);
            }
        }
        m_textfield = parent.emplace_back<Yoga::InputTextField>();
        auto validator = std::make_unique<ValidatorType>();

        m_textfield->set_validator(std::move(validator));
        m_textfield->set_text(s_val);
        m_init_text = m_textfield->text();
        return *m_textfield;
    }
private:
    // The value as a number of the control, none for a value of another type.
    static std::optional<NumType> number(const std::optional<PluginParamValue>& value)
    {
        if (!value) {
            return std::nullopt;
        }
        if (const double* v{std::get_if<double>(&*value)}) {
            if constexpr (std::is_floating_point_v<NumType>) {
                return *v;
            }
            return std::nullopt;
        }
        if (const int* v{std::get_if<int>(&*value)}) {
            return static_cast<NumType>(*v);
        }
        return std::nullopt;
    }

    const PluginParamDef& m_param_def;
    std::optional<PluginParamValue> m_init_value;
    std::optional<NumType> m_init_number;
    std::string m_init_text;
    Yoga::InputTextField* m_textfield{nullptr};
};

template <typename ValueT>
class ComboBoxControl : public Details::IParamControl
{
public:
    using Labels = std::vector<std::string>;
    using Values = std::vector<ValueT>;

    ComboBoxControl(
        const PluginParamDef& param_def,
        Values  allowed_values,
        Labels labels,
        const std::optional<PluginParamValue>& init_value
    ) :
        m_param_def(param_def),
        m_values(std::move(allowed_values)),
        m_labels(std::move(labels))
    {
        std::optional<PluginParamValue> val = init_value.has_value() ? init_value.value() : param_def.default_value;
        // A value of another type, e.g. the name of a font, selects nothing.
        if (const ValueT* init = val.has_value() ? std::get_if<ValueT>(&val.value()) : nullptr) {
            m_init_value = *init;
            if (auto it = std::ranges::find(m_values, *init); it != m_values.end()) {
                m_init_index = std::distance(m_values.begin(), it);
            } else if constexpr (std::is_same_v<ValueT, std::string>) {
                // A value which is not among the choices is offered too, so that the dialog
                // applied unchanged keeps it.
                m_init_index = m_values.size();
                m_values.push_back(*init);
                m_labels.push_back(*init);
            }
        }
    }

    PluginParamValue value() const override
    {
        const int index{m_combobox->current_index()};
        if (index < 0 || static_cast<std::size_t>(index) >= m_values.size()) {
            // No choice, e.g. a plugin without allowed values or no font installed.
            return m_init_value.value_or(ValueT{});
        }
        return m_values[static_cast<std::size_t>(index)];
    }

    Yoga::Item& emplace_control(Yoga::Item& parent) override
    {
        m_combobox = parent.emplace_back<Yoga::ComboBox>(m_labels);
        if (m_init_index.has_value()) {
            m_combobox->set_current_index(m_init_index.value());
        }
        return *m_combobox;
    }
private:
    const PluginParamDef& m_param_def;
    std::optional<size_t> m_init_index;
    std::optional<ValueT> m_init_value;
    Values m_values;
    Labels m_labels;
    Yoga::ComboBox* m_combobox{nullptr};
};

} // namespace

PluginDialog::PluginDialog(ProcessFunction process_function, FontsProvider fonts_provider) :
    Dialog("PluginDialog"),
    m_process_function(std::move(process_function)),
    m_fonts_provider(std::move(fonts_provider))
{
    append_tab("");

    this->set_closable(true);
    content_item()->set_modal(true);
    set_movable(true);
    content()->set_gap(5);
}

void PluginDialog::set_confirm_label(std::string label)
{
    m_confirm_label = std::move(label);
}

void
PluginDialog::show_plugin(const PluginMeta& plugin_meta, const PluginParamValueMap& param_values)
{
    using namespace Yoga;

    m_meta = plugin_meta;

    m_param_controls.clear();
    while (!content()->items().empty()) {
        content()->remove(content()->get_item(0));
    }

    remove_tab(0);
    append_tab(plugin_meta.title.value_or(plugin_meta.id));

    content()->set_orientation(Orientation::Vertical);

    const float row_padding = 5.f;
    const float row_gap = 10.f;
    const Paddings button_padding(15.f, 5.f);

    const bool has_font_param = std::ranges::any_of(
        plugin_meta.params,
        [](const PluginParamDef& param) { return param.type == "font"; }
    );
    if (has_font_param)
        std::tie(m_fonts, m_default_font_name) = m_fonts_provider();

    for (const auto& param : plugin_meta.params) {
        auto init_it = param_values.find(param.name);
        auto init_value =
            init_it == param_values.end() ? param.default_value : std::make_optional(init_it->second);
        if (param.type == "string") {
            emplace_string_param(param, init_value);
        } else if (param.type == "float") {
            emplace_float_param(param, init_value);
        } else if (param.type == "int") {
            emplace_int_param(param, init_value);
        } else if (param.type == "bool") {
            emplace_bool_param(param, init_value);
        } else if (param.type == "combobox") {
            emplace_combobox_param(param, param.allowed_values, init_value);
        } else if (param.type == "font") {
            emplace_combobox_param(param, m_fonts, resolve_font(init_value, param.default_value));
        } else {
            // The other parameters can still be edited; the value of this one is not changed.
            SPDLOG_WARN(
                "Parameter {} of plugin {} has an unsupported type {}, it is not shown.",
                param.name,
                plugin_meta.id,
                param.type
            );
        }
    }
    Item* buttons_row = content()->emplace_back<Item>();
    buttons_row->set_orientation(Orientation::Horizontal);
    buttons_row->set_flex_grow(1.f);
    buttons_row->set_padding(row_padding);
    buttons_row->set_gap(row_gap);
    buttons_row->set_justify_content(YGJustifyCenter);

    constexpr int button_height = 40;

    LayoutButton* ok_btn = buttons_row->emplace_back<LayoutButton>(
        m_confirm_label.empty() ? Biz::_u8L("Run") : m_confirm_label
    );
    ok_btn->set_content_padding(button_padding);
    // A font parameter needs a font to select.
    ok_btn->set_enabled(!has_font_param || !m_fonts.empty());
    ok_btn->callbacks().action = [this]()
    {
        if (m_process_function) {
            PluginParamValueMap param_values;
            collect_values(param_values);
            m_process_function(m_meta.value(), param_values);
        }
        close_action();
    };
    ok_btn->set_flex_grow(2);
    ok_btn->set_background_color(Platform::Color::AccentPrimary);
    ok_btn->set_label_font_type(Render::ImguiFontType::Bold);
    ok_btn->set_min_height(button_height);


    LayoutButton* cancel_btn = buttons_row->emplace_back<LayoutButton>(Biz::_u8L("Cancel"));
    cancel_btn->set_content_padding(button_padding);
    cancel_btn->callbacks().action = [this]()
    { close_action(); };
    cancel_btn->set_flex_grow(1);
    cancel_btn->set_min_height(button_height);

    content()->set_min_width(400_fpx);

    open();
}

std::optional<PluginParamValue> PluginDialog::resolve_font(
    const std::optional<PluginParamValue>& init_value,
    const std::optional<PluginParamValue>& plugin_default
) const
{
    auto find_font = [this](const std::optional<PluginParamValue>& value)
    {
        if (!value.has_value())
            return m_fonts.end();
        if (auto* font = std::get_if<Domain::FontDescriptor>(&*value)) {
            if (auto it = std::ranges::find(m_fonts, *font); it != m_fonts.end())
                return it;
        }
        std::string font_name;
        if (auto* name = std::get_if<std::string>(&*value))
            font_name = *name;
        else if (auto* font = std::get_if<Domain::FontDescriptor>(&*value))
            font_name = font->name;
        if (font_name.empty())
            return m_fonts.end();
        return std::ranges::find_if(
            m_fonts,
            [&font_name](const Domain::FontDescriptor& f)
            { return f.name == font_name || f.path == font_name; }
        );
    };
    // The font list is read again for each dialog, a font selected before can be uninstalled since.
    for (const std::optional<PluginParamValue>& candidate :
         {init_value, plugin_default, std::optional<PluginParamValue>(m_default_font_name)})
    {
        if (auto it = find_font(candidate); it != m_fonts.end())
            return *it;
    }
    if (!m_fonts.empty())
        return m_fonts.front();
    return std::nullopt;
}

void PluginDialog::emplace_string_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row = emplace_row(param.label.c_str());
    auto [it, _] =
        m_param_controls.emplace(param.name, std::make_unique<StringControl>(param, default_value));
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_float_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row     = emplace_row(param.label.c_str());
    using Control = NumberControl<Yoga::DoubleValidator, double>;
    auto [it, _]  = m_param_controls.emplace(
        param.name,
        std::make_unique<Control>(param, std::move(default_value))
    );
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_int_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row     = emplace_row(param.label.c_str());
    using Control = NumberControl<Yoga::IntValidator, int>;
    auto [it, _]  = m_param_controls.emplace(
        param.name,
        std::make_unique<Control>(param, std::move(default_value))
    );
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_bool_param(
    const PluginParamDef& param,
    std::optional<PluginParamValue> default_value
)
{
    auto& row = emplace_row();
    auto [it, _] = m_param_controls.emplace(
        param.name,
        std::make_unique<BoolControl>(param, std::move(default_value))
    );
    style_control(it->second->emplace_control(row));
}

void PluginDialog::emplace_combobox_param(
    const PluginParamDef& param,
    const std::vector<std::string>& allowed_values,
    const std::optional<PluginParamValue>& default_value
)
{
    // Labelled like the other parameters, a choice alone does not tell what it is for.
    auto& row    = emplace_row(param.label.c_str());
    auto [it, _] = m_param_controls.emplace(
        param.name,
        std::make_unique<ComboBoxControl<std::string>>(param, allowed_values, allowed_values, default_value)
    );
    style_control(it->second->emplace_control(row));

}

void PluginDialog::emplace_combobox_param(
    const PluginParamDef& param,
    const std::vector<Domain::FontDescriptor>& allowed_values,
    const std::optional<PluginParamValue>& default_value
)
{
    auto& row = emplace_row();
    using CBC = ComboBoxControl<Domain::FontDescriptor>;
    CBC::Labels labels;
    std::ranges::transform(allowed_values, std::back_inserter(labels), [](const auto& f) { return f.name; });

    auto [it, _] = m_param_controls.emplace(
        param.name,
        std::make_unique<CBC>(param, allowed_values, labels, default_value)
    );
    style_control(it->second->emplace_control(row));

}



Yoga::Item& PluginDialog::emplace_row(const char* label)
{
    auto* row = content()->emplace_back<Yoga::Item>();
    row->set_orientation(Yoga::Orientation::Horizontal);
    row->set_flex_grow(1.f);
    row->set_flex_shrink(0.f);
    row->set_justify_content(YGJustifySpaceBetween);
    row->set_align_items(YGAlignCenter);

    if (label) {
        row->emplace_back<Yoga::Text>(label)->set_flex_grow(1.f);
    }

    return *row;
}

void PluginDialog::style_control(Yoga::Item& ctrl)
{
    ctrl.set_flex_grow(3);
}

void PluginDialog::collect_values(PluginParamValueMap& param_values) const
{
    for (const auto& [k, v] : m_param_controls) {
        param_values[k] = v->value();
    }
}
}