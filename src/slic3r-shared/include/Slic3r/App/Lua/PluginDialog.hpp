#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "Slic3r/App/Lua/Plugin.hpp"
#include "Slic3r/App/Yoga/Dialog.hpp"
#include "Slic3r/Domain/TextConfiguration.hpp"

namespace Slic3r::App::Lua {

namespace Details {

class IParamControl
{
public:
    virtual ~IParamControl() = default;
    virtual PluginParamValue value() const = 0;
    virtual Yoga::Item& emplace_control(Yoga::Item& parent) = 0;
};

using IParamControlPtr = std::unique_ptr<IParamControl>;

/**
 * @brief The text a number field of the dialog shows for a value: the shortest text which reads
 * back as the same value, so an untouched value is not rounded.
 */
std::string number_text(double value);
using IParamControlMap = std::map<std::string, IParamControlPtr>;

}

class PluginDialog : public Yoga::Dialog
{
public:
    using ProcessFunction =
        std::function<void(const PluginMeta& meta, const PluginParamValueMap& param_values)>;
    /// Returns the fonts offered by "font" parameters and the path of the default one. Listing the
    /// installed fonts can be slow, so it is called only to show a plugin with a "font" parameter.
    using FontsProvider = std::function<std::pair<Domain::FontList, std::string>()>;
    PluginDialog(ProcessFunction process_function, FontsProvider fonts_provider);

    void show_plugin(const PluginMeta& plugin_meta, const PluginParamValueMap& param_values);

    /// The label of the button which passes the values to the process function, "Run" by default
    /// (e.g. "Apply" for a dialog which only edits the values).
    void set_confirm_label(std::string label);

private:
    void emplace_string_param(const PluginParamDef& param, std::optional<PluginParamValue> default_value);
    void emplace_float_param(const PluginParamDef& param, std::optional<PluginParamValue> default_value);
    void emplace_int_param(const PluginParamDef& param, std::optional<PluginParamValue> default_value);
    void emplace_bool_param(const PluginParamDef& param, std::optional<PluginParamValue> default_value);
    void emplace_combobox_param(
        const PluginParamDef& param,
        const std::vector<std::string>& allowed_values,
        const std::optional<PluginParamValue>& default_value
    );
    void emplace_combobox_param(
        const PluginParamDef& param,
        const std::vector<Domain::FontDescriptor>& allowed_values,
        const std::optional<PluginParamValue>& default_value
    );

    /// Font of the current font list to select for a font parameter: the font selected before, the
    /// font named by the plugin, the default font of the application, or the first font. None when the
    /// font list is empty.
    std::optional<PluginParamValue> resolve_font(
        const std::optional<PluginParamValue>& init_value,
        const std::optional<PluginParamValue>& plugin_default
    ) const;

    Yoga::Item& emplace_row(const char* label=nullptr);
    void style_control(Yoga::Item& ctrl);

    void collect_values(PluginParamValueMap& param_values) const;

private:
    std::optional<PluginMeta> m_meta;
    Details::IParamControlMap m_param_controls;
    ProcessFunction m_process_function;
    FontsProvider m_fonts_provider;
    Domain::FontList m_fonts;
    std::string m_default_font_name;
    std::string m_confirm_label;
};

}
