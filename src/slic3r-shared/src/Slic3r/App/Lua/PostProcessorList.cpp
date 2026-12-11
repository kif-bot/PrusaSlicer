#include "Slic3r/App/Lua/PostProcessorList.hpp"

#include "Slic3r/Domain/PostProcessPlan.hpp"
#include "Slic3r/Domain/Preset/HwConfig.hpp"

#include <algorithm>
#include <map>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace Slic3r::App::Lua {

namespace {

using Domain::PostProcessorParamValue;

// The value as an entry stores it for the parameter, none for a value an entry cannot store (a
// font) or of another type.
std::optional<PostProcessorParamValue>
entry_value(const PluginParamValue& value, const PostProcessorParamValue& default_value)
{
    return std::visit(
        [&default_value]<typename T>(const T& v) -> std::optional<PostProcessorParamValue>
        {
            if constexpr (std::is_same_v<T, Domain::FontDescriptor>) {
                return std::nullopt;
            } else if constexpr (std::is_same_v<T, int>) {
                if (std::holds_alternative<double>(default_value)) {
                    return static_cast<double>(v);
                }
                if (std::holds_alternative<int>(default_value)) {
                    return v;
                }
                return std::nullopt;
            } else {
                if (std::holds_alternative<T>(default_value)) {
                    return v;
                }
                return std::nullopt;
            }
        },
        value
    );
}

PluginParamValue to_plugin_value(const PostProcessorParamValue& value)
{
    return std::visit([](const auto& v) -> PluginParamValue { return v; }, value);
}

// The entry which adds the post-processor, with its defaults.
Domain::PostProcessorEntry new_entry(const InstalledPostProcessor& post_processor)
{
    Domain::PostProcessorEntry entry;
    entry.plugin  = post_processor.id;
    entry.version = post_processor.bundle_version;
    return entry;
}

} // namespace

std::vector<PostProcessorListRow> post_processor_list_rows(
    const Domain::PostProcessorList list,
    const std::vector<std::string>& values,
    const PostProcessPlanResolver& resolver,
    const Domain::Preset::HwPrinterConfig& hw_config
)
{
    std::map<std::string, InstalledPostProcessor> installed;
    for (InstalledPostProcessor& post_processor : resolver.installed(hw_config)) {
        std::string id{post_processor.id};
        installed.emplace(std::move(id), std::move(post_processor));
    }

    std::vector<PostProcessorListRow> rows;
    rows.reserve(values.size());
    // Every valid entry enabled, so that the resolver checks the disabled ones too.
    std::vector<std::string> probe;
    probe.reserve(values.size());
    for (const std::string& text : values) {
        PostProcessorListRow row{.text = text};
        if (tl::expected<Domain::PostProcessorEntry, std::string>
                entry{Domain::PostProcessorEntry::parse(text)})
        {
            row.enabled = entry->enabled;
            if (const auto it{installed.find(entry->plugin)}; it != installed.end()) {
                row.title     = it->second.title;
                row.installed = it->second;
            } else {
                row.title = entry->plugin;
            }
            Domain::PostProcessorEntry enabled{*entry};
            enabled.enabled = true;
            probe.push_back(enabled.serialize());
            row.entry = std::move(*entry);
        } else {
            row.enabled         = !Domain::is_disabled_post_processor_entry(text);
            row.problem         = Domain::PostProcessorIssueKind::InvalidEntry;
            row.problem_message = "Invalid entry: " + entry.error();
            // A disabled invalid entry, which the resolver would not check.
            probe.push_back(R"({"enabled":false})");
        }
        rows.push_back(std::move(row));
    }

    const std::vector<std::string> none;
    const bool print{list == Domain::PostProcessorList::Print};
    const Domain::PostProcessPlan plan{
        resolver.resolve(print ? probe : none, print ? none : probe, hw_config)
    };
    const auto row_of =
        [&rows, list](const Domain::PostProcessPlanIssue& issue) -> PostProcessorListRow*
    {
        if (!issue.source || issue.source->list != list || issue.source->index >= rows.size()) {
            return nullptr;
        }
        return &rows[issue.source->index];
    };
    for (const Domain::PostProcessPlanIssue& error : plan.errors) {
        PostProcessorListRow* row{row_of(error)};
        if (row != nullptr && !row->problem) {
            row->problem         = error.kind;
            row->problem_message = error.message;
        }
    }
    for (const Domain::PostProcessPlanIssue& warning : plan.warnings) {
        if (PostProcessorListRow * row{row_of(warning)}) {
            row->warnings.push_back(warning.message);
        }
    }
    return rows;
}

std::vector<InstalledPostProcessor> addable_post_processors(
    const PostProcessPlanResolver& resolver,
    const Domain::Preset::HwPrinterConfig& hw_config
)
{
    std::vector<InstalledPostProcessor> result{resolver.installed(hw_config)};
    // A plugin whose id or version an entry cannot store would only add an invalid entry.
    std::erase_if(
        result,
        [](const InstalledPostProcessor& p) { return !p.compatible || !new_entry(p).validate(); }
    );
    std::ranges::stable_sort(
        result,
        [](const InstalledPostProcessor& a, const InstalledPostProcessor& b)
        { return std::tie(a.title, a.id) < std::tie(b.title, b.id); }
    );
    return result;
}

std::vector<std::string>
add_post_processor(std::vector<std::string> values, const InstalledPostProcessor& post_processor)
{
    const Domain::PostProcessorEntry entry{new_entry(post_processor)};
    if (entry.validate()) {
        values.push_back(entry.serialize());
    }
    return values;
}

std::vector<std::string> remove_post_processor(std::vector<std::string> values, std::size_t index)
{
    if (index < values.size()) {
        values.erase(values.begin() + static_cast<std::ptrdiff_t>(index));
    }
    return values;
}

std::vector<std::string>
move_post_processor(std::vector<std::string> values, std::size_t index, const bool up)
{
    // An invalid entry can only be removed (D20).
    if (index >= values.size() || !Domain::PostProcessorEntry::parse(values[index])) {
        return values;
    }
    if (up && index > 0) {
        std::swap(values[index], values[index - 1]);
    } else if (!up && index + 1 < values.size()) {
        std::swap(values[index], values[index + 1]);
    }
    return values;
}

tl::expected<std::vector<std::string>, std::string>
set_post_processor_enabled(std::vector<std::string> values, std::size_t index, const bool enabled)
{
    if (index >= values.size()) {
        return tl::unexpected{std::string{"No such entry."}};
    }
    tl::expected<std::string, std::string> edited{Domain::edit_post_processor_entry(
        values[index],
        [enabled](Domain::PostProcessorEntry& entry) { entry.enabled = enabled; }
    )};
    if (!edited) {
        return tl::unexpected{std::move(edited.error())};
    }
    values[index] = std::move(*edited);
    return values;
}

std::vector<PluginParamDef>
post_processor_dialog_params(const InstalledPostProcessor& post_processor)
{
    std::vector<PluginParamDef> result;
    for (const PluginParamDef& def : post_processor.params) {
        const std::optional<PostProcessorParamValue> default_value{param_default(def)};
        if (!default_value) {
            continue;
        }
        const bool choice{
            def.type == "combobox" && std::holds_alternative<std::string>(*default_value)
        };
        if (choice && def.allowed_values.empty()) {
            // Nothing to choose from (e.g. a mistyped allowed_values): the value stays as it is.
            continue;
        }
        PluginParamDef shown{def};
        shown.default_value = to_plugin_value(*default_value);
        if (!choice) {
            // The control the slicing reads the value as, e.g. a float for a "double".
            shown.type = std::visit(
                []<typename T>(const T&) -> std::string
                {
                    if constexpr (std::is_same_v<T, bool>) {
                        return "bool";
                    } else if constexpr (std::is_same_v<T, int>) {
                        return "int";
                    } else if constexpr (std::is_same_v<T, double>) {
                        return "float";
                    } else {
                        return "string";
                    }
                },
                *default_value
            );
        }
        result.push_back(std::move(shown));
    }
    return result;
}

PluginParamValueMap post_processor_dialog_values(
    const Domain::PostProcessorEntry& entry,
    const InstalledPostProcessor& post_processor
)
{
    PluginParamValueMap result;
    for (const PluginParamDef& def : post_processor.params) {
        const std::optional<PostProcessorParamValue> default_value{param_default(def)};
        if (!default_value) {
            continue;
        }
        PostProcessorParamValue value{*default_value};
        if (const auto given{entry.params.find(def.name)}; given != entry.params.end()) {
            if (std::optional<PostProcessorParamValue>
                    converted{entry_value(to_plugin_value(given->second), *default_value)})
            {
                value = std::move(*converted);
            }
        }
        result.insert_or_assign(def.name, to_plugin_value(value));
    }
    return result;
}

tl::expected<std::vector<std::string>, std::string> set_post_processor_params(
    std::vector<std::string> values,
    std::size_t index,
    const PluginParamValueMap& dialog_values,
    const InstalledPostProcessor& post_processor
)
{
    if (index >= values.size()) {
        return tl::unexpected{std::string{"No such entry."}};
    }
    // The list may have changed while the dialog was open.
    if (const tl::expected<Domain::PostProcessorEntry, std::string>
            current{Domain::PostProcessorEntry::parse(values[index])};
        current && current->plugin != post_processor.id)
    {
        return tl::unexpected{std::string{"The entry is of another post-processor."}};
    }
    tl::expected<std::string, std::string> edited{Domain::edit_post_processor_entry(
        values[index],
        [&](Domain::PostProcessorEntry& entry)
        {
            for (const PluginParamDef& def : post_processor.params) {
                const std::optional<PostProcessorParamValue> default_value{param_default(def)};
                const auto given{dialog_values.find(def.name)};
                if (!default_value || given == dialog_values.end()) {
                    continue;
                }
                const std::optional<PostProcessorParamValue> value{
                    entry_value(given->second, *default_value)
                };
                if (!value || *value == *default_value) {
                    entry.params.erase(def.name);
                } else if (!Domain::post_processor_param_problem(def.name, *value)) {
                    entry.params.insert_or_assign(def.name, *value);
                }
                // Otherwise the configured value stays: an entry cannot store e.g. a choice which
                // is not UTF-8 or the result of 0/0 in a number field.
            }
            entry.version = post_processor.bundle_version;
        }
    )};
    if (!edited) {
        return tl::unexpected{std::move(edited.error())};
    }
    values[index] = std::move(*edited);
    return values;
}

} // namespace Slic3r::App::Lua
