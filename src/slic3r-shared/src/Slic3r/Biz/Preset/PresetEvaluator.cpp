#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"

#include "PresetMatchRuleFactor.hpp"

#include <fmt/ranges.h>
#include "Slic3r/Biz/Preset/PresetCollectionEvaluator.hpp"
#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"
#include "Slic3r/Biz/I18N/I18N.hpp"
#include "Slic3r/Domain/ConfigPack.hpp"
#include "Slic3r/Domain/RemovedConfigOptions.hpp"
#include "Slic3r/Uuid.hpp"
#include "Slic3r/TypeInfo.hpp"
#include "Slic3r/Log.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <ranges>
#include <set>
#include <tuple>
#include <utility>


namespace Slic3r::Biz::Preset {

namespace {
std::string fmt_last_location()
{
    auto val = ScopedSourceLocation::last_source_location();
    return val.has_value() ? val->to_string() : "";
}


template <typename T, typename... Ts>
struct AnyTypeOf
{
    static constexpr bool value = (std::is_same<T, Ts>::value || ...);
};

template <typename FromType, typename ToType>
struct ValueCast
{
    static constexpr bool defined = false;
};

/**
 * @brief A number of a preset document which the type of its item cannot hold exactly.
 */
class InvalidNumber : public Slic3r::Exception
{
    using Slic3r::Exception::Exception;
};

/**
 * @brief Converts a number of a preset document to the integral type of an item, without
 * dropping a fraction or overflowing: an int takes a whole number in its range, a bool takes
 * 0 or 1.
 * @throw InvalidNumber naming @p value if @p ToType cannot hold it.
 */
template <typename ToType>
ToType exact_integral_value(double value)
{
    if constexpr (std::is_same_v<ToType, bool>) {
        if (value != 0. && value != 1.) {
            throw InvalidNumber{fmt::format("{} is not a boolean value, use true or false", value)};
        }
        return value == 1.;
    } else {
        static_assert(std::is_same_v<ToType, int>);
        if (!std::isfinite(value) || value != std::trunc(value)) {
            throw InvalidNumber{fmt::format("{} is not a whole number", value)};
        }
        // Both limits convert to double exactly.
        constexpr int min{std::numeric_limits<int>::min()};
        constexpr int max{std::numeric_limits<int>::max()};
        if (value < min || value > max) {
            throw InvalidNumber{
                fmt::format("{} is out of the range of a whole number, {} to {}", value, min, max)
            };
        }
        return static_cast<int>(value);
    }
}

template <>
struct ValueCast<double, bool>
{
    static constexpr bool defined = true;

    static bool cast(double v)
    {
        return exact_integral_value<bool>(v);
    }
};

template <>
struct ValueCast<double, int>
{
    static constexpr bool defined = true;

    static int cast(double v)
    {
        return exact_integral_value<int>(v);
    }
};

template <>
struct ValueCast<double, std::optional<int>>
{
    static constexpr bool defined = true;

    static std::optional<int> cast(double v)
    {
        return exact_integral_value<int>(v);
    }
};

template <>
struct ValueCast<double, Domain::Percentage>
{
    static constexpr bool defined = true;

    static constexpr Domain::Percentage cast(double v)
    {
        return Domain::Percentage{v};
    }
};

template <>
struct ValueCast<double, Domain::FloatOrPercentage>
{
    static constexpr bool defined = true;

    static Domain::FloatOrPercentage cast(double v)
    {
        return Domain::FloatOrPercentage{v};
    }
};

template <>
struct ValueCast<Domain::Percentage, Domain::FloatOrPercentage>
{
    static constexpr bool defined = true;

    static Domain::FloatOrPercentage cast(Domain::Percentage v)
    {
        return Domain::FloatOrPercentage{v};
    }
};

template <typename FromScalarT, typename ToScalarT>
    requires ValueCast<FromScalarT, ToScalarT>::defined
struct ValueCast<std::vector<FromScalarT>, std::vector<ToScalarT>>
{
    static constexpr bool defined = true;

    static std::vector<ToScalarT> cast(const std::vector<FromScalarT>& v)
    {
        std::vector<ToScalarT> dest;
        dest.reserve(v.size());
        for (std::size_t i = 0; i < v.size(); ++i) {
            try {
                dest.push_back(ValueCast<FromScalarT, ToScalarT>::cast(v[i]));
            } catch (const InvalidNumber& error) {
                throw InvalidNumber{
                    fmt::format("{} (value {} of {})", error.what(), i + 1, v.size())
                };
            }
        }
        return dest;
    }
};

static_assert(ValueCast<std::vector<double>, std::vector<bool>>::defined);

/**
 * @brief The value issues of all evaluators of this run, for take_new_preset_value_issues().
 *
 * Each issue is kept once per run, as a preset is evaluated again for every printer configuration,
 * after a preset update and for a loaded project. The issues seen are never forgotten (but by
 * forget_preset_value_issues()): a value which is fixed and broken again in the same run is not
 * reported again, a restart reports it. An issue is identified by the display name of the preset,
 * so two presets of the same name with the same bad value of an item are reported as one.
 */
class ValueIssueRegistry
{
public:
    static ValueIssueRegistry& instance()
    {
        static ValueIssueRegistry registry;
        return registry;
    }

    /**
     * @brief Keeps @p issue unless it was seen in this run. Returns whether it is new.
     */
    bool add(PresetValueIssue issue)
    {
        std::lock_guard lock{m_mutex};
        if (!m_seen.emplace(issue.preset, issue.key, issue.message).second) {
            return false;
        }
        m_new.push_back(std::move(issue));
        return true;
    }

    std::vector<PresetValueIssue> take_new()
    {
        std::lock_guard lock{m_mutex};
        return std::exchange(m_new, {});
    }

    void forget()
    {
        std::lock_guard lock{m_mutex};
        m_seen.clear();
        m_new.clear();
    }

private:
    std::mutex m_mutex;
    std::set<std::tuple<std::string, std::string, std::string>> m_seen;
    std::vector<PresetValueIssue> m_new;
};

/**
 * @brief Reports a value of the preset @p preset which @p item cannot hold; the item is left
 * unchanged. @p message names the value, @p details are logged after it. Logged once per run like
 * the issue, a preset is evaluated for many printer configurations.
 */
void report_invalid_value(
    std::string_view preset,
    const Domain::ConfigItem& item,
    const std::string& message,
    std::string_view details = {}
)
{
    if (!ValueIssueRegistry::instance()
             .add({.preset = std::string{preset}, .key = item.name(), .message = message}))
    {
        return;
    }
    SPDLOG_ERROR(
        "[{}]: Invalid value of item {}: {}{} (preset '{}')",
        fmt_last_location(),
        item.name(),
        message,
        details,
        preset
    );
}

/**
 * @brief Reports a value of the preset @p preset of a type which @p item cannot hold; the item is
 * left unchanged.
 */
void report_type_mismatch(
    std::string_view preset,
    const Domain::ConfigItem& item,
    const std::string& source_type,
    const std::string& dest_type
)
{
    if (!ValueIssueRegistry::instance().add(
            {.preset  = std::string{preset},
             .key     = item.name(),
             .message = fmt::format(
                 "the value does not fit the type of the item ({} given, {} expected)",
                 source_type,
                 dest_type
             )}
        ))
    {
        return;
    }
    SPDLOG_ERROR(
        "[{}]: Type mismatched for item {}: source type: {}  dest type: {} (preset '{}')",
        fmt_last_location(),
        item.name(),
        source_type,
        dest_type,
        preset
    );
}

template <typename FromType>
struct CastingGetterVisitor
{
    Domain::ConfigItem& item;
    const FromType& value;
    std::string_view preset;

    template <typename ToType>
        requires ValueCast<FromType, ToType>::defined
    bool operator()(const ToType&)
    {
        try {
            item.set(ValueCast<FromType, ToType>::cast(value));
        } catch (const InvalidNumber& error) {
            report_invalid_value(preset, item, error.what());
            return false;
        }
        return true;
    }

    template <typename ToType>
        requires(!ValueCast<FromType, ToType>::defined && std::is_same_v<FromType, ToType>)
    bool operator()(const ToType&)
    {
        item.set(value);
        return true;
    }

    template <typename ToType>
        requires(!ValueCast<FromType, ToType>::defined && !std::is_same_v<FromType, ToType>)
    bool operator()(const ToType& dest)
    {
        if constexpr (Domain::is_std_vector_v<FromType> && Domain::is_std_vector_v<ToType>) {
            // if we have empty vector as source, we don't really care about the FromType/ToType
            // so let's allow casting empty vector of any type to vector of any type
            if (value.empty()) {
                ToType dest_value{};
                item.set(dest_value);
                return true;
            }
        }
        report_type_mismatch(preset, item, type_name(value), type_name(dest));
        return false;
    }
};

struct ConfigValueSetterVisitor
{
    Domain::ConfigItem& item;
    const bool is_override;
    std::string_view preset;

    ConfigValueSetterVisitor(const Domain::FindResult& result, std::string_view preset) :
        item(*result.item),
        is_override(result.is_override),
        preset(preset)
    {}

    /**
     * @brief Sets a serialized value (e.g. an enum value name) which the item may reject, as
     * profiles may contain values unknown to this version of the application.
     */
    template <typename ValueType>
    bool set_serialized(const ValueType& v)
    {
        try {
            item.set(v);
        } catch (const Domain::InvalidConfigValue& error) {
            // The accepted values are logged only, they can be many for a notification.
            report_invalid_value(
                preset,
                item,
                fmt::format("unknown value '{}'", error.value()),
                fmt::format(", accepted values are: {}", fmt::join(error.accepted_values(), ", "))
            );
            return false;
        }
        return true;
    }

    /*
    std::monostate,
    Bools, Doubles, Ints, OptInts, FloatOrPercentages, Vec2ds, Strings,
    bool, double, int, Percentage, Vec2d, std::string
     */
    bool operator()(const std::monostate& v)
    {
        if (!is_override) {
            item.set<std::optional<int>>(std::nullopt);
            return true;
        }
        return false;
    }

    template <typename ValueType>
        requires AnyTypeOf<ValueType, double, Domain::Percentage, Domain::Preset::FloatOrPercentages>::value
    bool operator()(const ValueType& v)
    {
        return item.visit(CastingGetterVisitor<ValueType>{item, v, preset});
    }

    template <typename ValueType>
        requires AnyTypeOf<ValueType, std::string>::value
    bool operator()(const ValueType& v)
    {
        if (!item.holds_alternative<ValueType>() && !item.holds_alternative<Domain::EnumWrapper>()) {
            std::string dest_type_name = item.value().visit([](const auto& v) {
                return type_name(v);
            });
            report_type_mismatch(preset, item, type_name(v), dest_type_name);
            return false;
        }
        return set_serialized(v);
    }

    template <typename ValueType>
        requires AnyTypeOf<ValueType, Domain::Preset::Strings>::value
    bool operator()(const ValueType& v)
    {
        if (item.holds_alternative<std::string>()) {
            item.set(fmt::format("{}", fmt::join(v, ",")));
        } else if (!item.holds_alternative<ValueType>()
                   && !item.holds_alternative<Domain::EnumVectorWrapper>())
        {
            std::string dest_type_name = item.value().visit([](const auto& v) {
                return type_name(v);
            });
            report_type_mismatch(preset, item, type_name(v), dest_type_name);
            return false;
        } else
            return set_serialized(v);
        return true;
    }

    template <typename ValueType>
        requires AnyTypeOf<
            ValueType,
            Domain::Vec2ds
        >::value
    bool operator()(const ValueType& v)
    {
        if (item.holds_alternative<std::string>()) {
            std::vector<std::string> values;
            for (const auto& vi : v)
                values.emplace_back(fmt::format("{}x{}", vi[0], vi[1]));
            item.set(fmt::format("{}", fmt::join(values, ",")));
        } else if (!item.holds_alternative<ValueType>()) {
            std::string dest_type_name = item.value().visit([](const auto& v) {
                return type_name(v);
            });
            report_type_mismatch(preset, item, type_name(v), dest_type_name);
            return false;
        } else
            item.set(v);
        return true;
    }

    template <typename ValueType>
        requires AnyTypeOf<
            ValueType,
            Domain::Preset::Bools,
            Domain::Preset::Doubles,
            Domain::Preset::Ints,
            Domain::Preset::OptInts,
            //Domain::Preset::Percentages,
            bool,
            int,
            Domain::Vec2d>::value
    bool operator()(const ValueType& v)
    {
        if (item.holds_alternative<ValueType>()) {
            item.set(v);
            return true;
        }


        if constexpr (Domain::is_std_vector_v<ValueType>) {
            bool set{false};
            try {
                set = item.visit(
                    [&v, &item = this->item]<typename T>(const T&) -> bool
                    {
                        if constexpr (Domain::is_std_vector_v<T>) {
                            if constexpr (ValueCast<ValueType, T>::defined) {
                                item.set(ValueCast<ValueType, T>::cast(v));
                                return true;
                            }

                            // if the vector is empty, it can be in incompatible type
                            // as the loader is unable to figure out what type the vector is
                            if (v.empty()) {
                                item.set(T{});
                                return true;
                            }
                        }
                        return false;
                    }
                );
            } catch (const InvalidNumber& error) {
                report_invalid_value(preset, item, error.what());
                return false;
            }
            if (set)
                return true;
        }

        std::string dest_type_name = item.value().visit([](const auto& v) {
            return type_name(v);
        });
        report_type_mismatch(preset, item, type_name(v), dest_type_name);
        return false;

    }
};

template <typename ConfigType>
    requires std::is_base_of_v<Domain::ConfigBox, ConfigType>
ConfigType config_values(
    const Domain::Preset::HwPrinterConfig& hw_config,
    const EvalPresetValueMap& values,
    std::string_view preset
)
{
    // Constructing ConfigType from ConfigDefinitions iterates all definitions and is
    // expensive. Use a prototype constructed once per type; cloning it is a cheap
    // vector copy that avoids the definition scan on every preset.
    static const ConfigType s_proto;
    ConfigType config = s_proto;
    for (const auto& [k, v] : values) {
        const auto q = config.find(k);
        if (q.item == nullptr) {
            if (const std::optional<std::string_view>
                    reason{Domain::removed_config_option_reason(k)})
            {
                SPDLOG_INFO(
                    "[{}]: The removed option {} is ignored: {}",
                    fmt_last_location(),
                    k,
                    *reason
                );
                continue;
            }
            SPDLOG_ERROR("[{}]: Invalid key {} for {}", fmt_last_location(), k, type_name(config));
            continue;
        }

        // An item with tool parity repeats its values for every tool, an empty value has none.
        const bool is_empty_vector = std::visit(
            []<typename T>(const T& value)
            {
                if constexpr (Domain::is_std_vector_v<T>)
                    return value.empty();
                else
                    return false;
            },
            v
        );
        if (q.item->def().require_tool_parity && is_empty_vector) {
            SPDLOG_ERROR(
                "[{}]: Empty value of item {}, a value per tool is required",
                fmt_last_location(),
                q.item->name()
            );
            ValueIssueRegistry::instance().add(
                {.preset  = std::string{preset},
                 .key     = q.item->name(),
                 .message = "the value is empty, a value per tool is required"}
            );
            continue;
        }

        if (std::visit(ConfigValueSetterVisitor{q, preset}, v)) {
            // if value was written and this is override, we need to enable that override
            if (q.is_override) {
                config.overrides.enable(q.item->name());
            }
            if (q.item->def().require_tool_parity) {
                // The value is not empty, it was checked above.
                const bool fitted = Domain::fit_to_tool_count(*q.item, hw_config.tool_count);
                ASSERT(fitted);
            }
        }
    }
    return config;
}

template <typename FdmConfigType, typename SlaConfigType>
Domain::Preset::EvaluatedPreset<FdmConfigType, SlaConfigType>::PresetValues config_values(
    const Domain::Preset::HwPrinterConfig& hw_config,
    const EvalPresetValueMap& values,
    std::string_view preset
)
{
    if (hw_config.technology == Domain::PrinterTechnology::FFF) {
        if constexpr (std::is_same_v<FdmConfigType, std::monostate>)
            PANIC("Unsupported config type");
        else
            return config_values<FdmConfigType>(hw_config, values, preset);
    }
    if (hw_config.technology == Domain::PrinterTechnology::SLA) {
        if constexpr (std::is_same_v<SlaConfigType, std::monostate>)
            PANIC("Unsupported config type");
        else
            return config_values<SlaConfigType>(hw_config, values, preset);
    }
    PANIC("Unsupported printer technology");
}

void update_printer_preset_from_hw_config(
    const Domain::Preset::HwPrinterConfig& hw_config,
    Domain::ConfigBox& printer_preset
)
{
    const auto it = printer_preset.find("printer_model");
    ASSERT(it.item != nullptr);
    it.item->set(hw_config.legacy_printer_model.value_or(hw_config.printer_id));
}


} // namespace

std::vector<PresetValueIssue> take_new_preset_value_issues()
{
    return ValueIssueRegistry::instance().take_new();
}

PresetValueIssueLines
describe_preset_value_issues(std::vector<PresetValueIssue> issues, std::size_t max_lines)
{
    // Few preset names, the rest is counted.
    constexpr std::size_t max_presets = 3;
    std::ranges::sort(
        issues,
        {},
        [](const PresetValueIssue& issue)
        { return std::tie(issue.key, issue.message, issue.preset); }
    );
    PresetValueIssueLines result;
    for (auto group = issues.begin(); group != issues.end();) {
        const auto group_end = std::find_if(
            group,
            issues.end(),
            [&group](const PresetValueIssue& issue)
            { return issue.key != group->key || issue.message != group->message; }
        );
        if (result.lines.size() == max_lines) {
            ++result.omitted;
        } else {
            const auto count = static_cast<std::size_t>(std::distance(group, group_end));
            std::vector<std::string> presets;
            for (auto it = group; it != group_end && presets.size() < max_presets; ++it) {
                presets.push_back(it->preset);
            }
            std::string named = fmt::format("{}", fmt::join(presets, ", "));
            if (count > presets.size()) {
                named = fmt::format(
                    // TRN Presets with a value that cannot be used: {0} is a list of preset names,
                    // {1} is the number of further presets.
                    fmt::runtime(_u8L("{0} and {1} more")),
                    named,
                    count - presets.size()
                );
            }
            result.lines.push_back(fmt::format("{}: {} ({})", group->key, group->message, named));
        }
        group = group_end;
    }
    return result;
}

void forget_preset_value_issues()
{
    ValueIssueRegistry::instance().forget();
}

bool PresetEvaluator::EvalPresetContext::has_same_values(const EvalPresetContext& rhs) const
{
    // last_node_location and conditions left intentionally
    return root_id == rhs.root_id
        && id == rhs.id
        && name == rhs.name
        && match_mode == rhs.match_mode
        && values == rhs.values
        && features == rhs.features
        && origin == rhs.origin;
}

template <typename FdmConfigType, typename SlaConfigType>
Domain::Preset::EvaluatedPreset<FdmConfigType, SlaConfigType> PresetEvaluator::preset_from_context(
    const Domain::Preset::HwPrinterConfig& hw_config,
    Domain::Preset::PresetKind kind,
    const EvalPresetContext& context
)
{

    ScopedSourceLocation location_scope{context.last_node_location};
    std::vector<std::string> conditions;
    if (!context.conditions.empty() || !context.negative_conditions.empty()) {
        std::ranges::transform(context.conditions, std::back_inserter(conditions),
            [](const std::string* p) { return *p; });
        std::ranges::transform(context.negative_conditions, std::back_inserter(conditions),
            [](const std::string* p) { return fmt::format("!({})", *p); });

        // remove duplicates
        auto to_remove = std::ranges::unique(conditions);
        conditions.erase(std::ranges::begin(to_remove), std::ranges::end(to_remove));
    }

    return {
        .kind       = kind,
        .origin     = context.origin,
        .user_file  = context.user_file,
        .root_id    = context.root_id,
        .id         = context.id.empty() ? generate_uuid() : context.id,
        .name       = context.name,
        .values     = config_values<FdmConfigType, SlaConfigType>(
            hw_config,
            context.values,
            context.name
        ),
        .features   = context.features,
        .conditions = conditions,
        .last_node_location = context.last_node_location
    };
}

PresetEvaluator::EvalPresetContexts PresetEvaluator::merged_same_presets(EvalPresetContexts presets)
{
    EvalPresetContexts ret;

    for (auto& p : presets) {
        const bool is_unique =
            std::ranges::none_of(ret, [&p](const auto& other) { return p.has_same_values(other); });
        if (is_unique) {
            ret.emplace_back(std::move(p));
        }
    }
    return ret;
}

void PresetEvaluator::build_named_presets()
{
    m_preset_ids.clear();
    for (const auto& [kind, presets] : m_presets)
        for (const auto& p : presets)
            collect_preset_ids(kind, p, {&p});
}

std::string_view preset_node_key(const Domain::Preset::PresetNode& node)
{
    return node.id.empty() && node.name.has_value() ? node.name.value() : node.id;
}

void PresetEvaluator::collect_preset_ids(
    PresetKind kind,
    const PresetNode& node,
    const PresetNodePath& node_path
)
{
    const std::string_view key = preset_node_key(node);
    if (!key.empty()) {
        const auto [it, inserted] = m_preset_ids[kind].emplace(std::string(key), node_path);
        // A variant with the key of its parent is supported: a reference to the parent also
        // selects such a variant (see `unconditional_inherits`). Any other node of the same
        // preset with a key already used cannot be referred to.
        const bool keyed_like_parent = it->second.size() + 1 == node_path.size()
            && std::ranges::equal(it->second, node_path | std::views::take(it->second.size()));
        if (!inserted && it->second.front() == node_path.front() && !keyed_like_parent) {
            SPDLOG_WARN(
                "{}: Preset node has the same id or name '{}' as another node of the same preset "
                "({}), which a reference to '{}' resolves to.",
                node.source_location.to_string(),
                key,
                it->second.back()->source_location.to_string(),
                key
            );
        }
    }

    for (const auto& v : node.variants) {
        PresetNodePath child_path = node_path;
        child_path.push_back(&v);
        collect_preset_ids(kind, v, child_path);
    }
}

const Domain::Preset::PresetNode* PresetEvaluator::find_node(PresetKind kind, std::string_view name) const
{
    auto presets_it = m_presets.find(kind);
    if (presets_it == m_presets.end())
        return nullptr;
    const auto& presets = presets_it->second;
    auto it             = std::find_if(
        presets.begin(),
        presets.end(),
        [&name](const auto& preset) { return preset.name == name; }
    );
    if (it == presets.end())
        return nullptr;
    return &*it;
}

void PresetEvaluator::fill_missing_tool_overrides_from_print(
    Domain::Preset::EvaluatedToolPrintPreset& tool_print_preset,
    const Domain::ConfigBox& print_config_box,
    const HwPrinterConfig& hw_config
)
{
    if (Domain::Preset::get_feature<bool>(hw_config.features, "multi_extruder").value_or(false)) {
        Domain::ConfigOverrides& tool_overrides = tool_print_preset.preset.config_box().overrides;
        for (Domain::ConfigItem& override_item : tool_overrides.all_items()) {
            const std::string& name = override_item.name();
            if (!tool_overrides.get(name).has_value()) {
                // ToolOverride is not set
                const Domain::ConfigItem* print_item = print_config_box.items.find(name);
                ASSERT(print_item);
                // Set it with Print value
                tool_overrides.set(name, print_item->value());
            }
        }
    }
}

PresetEvaluator::PresetEvaluator(
    const Domain::Preset::PresetCollection& presets,
    const Domain::Preset::VendorInfo& vendor_info
) :
    m_assert_handler_scope(std::make_unique<ScopedPresetEvalAssertHandler>()),
    m_presets(presets),
    m_vendor_info(vendor_info)
{
    build_named_presets();
}

PresetEvaluator::~PresetEvaluator() = default;

PresetEvaluator::EvaluatedPrinterPresets PresetEvaluator::evaluate(const HwPrinterConfig& hw_config, bool use_material_cache) const
{
    Expr::ValueMap printer_values;
    append_printer_values(printer_values, hw_config);

    ValueMaps printer_tools_values;
    for (const auto& tool : hw_config.tools) {
        Expr::ValueMap tool_values = printer_values;

        append_tool_values(tool_values, tool);
        printer_tools_values.emplace_back(tool_values);
    }

    // A vendor bundle does not have to contain presets of every kind, a missing kind has no
    // presets.
    const auto collection_eval = [this, &hw_config](PresetKind kind)
    {
        static const Domain::Preset::Presets no_presets;
        static const IdentifiedPresets no_preset_ids;
        const auto presets_it = m_presets.find(kind);
        const auto ids_it     = m_preset_ids.find(kind);
        return PresetCollectionEvaluator{
            presets_it != m_presets.end() ? presets_it->second : no_presets,
            ids_it != m_preset_ids.end() ? ids_it->second : no_preset_ids,
            m_eval,
            {},
            hw_config.name
        };
    };

    // 1. Printer preset
    PresetKind printer_kind = Domain::Preset::printer_kind(hw_config.technology);
    const PresetCollectionEvaluator printer_eval = collection_eval(printer_kind);
    auto printer_presets = printer_eval.eval_preset({printer_tools_values});
    if (printer_presets.empty())
        SPDLOG_ERROR(
            "No printer presets available for configuration {} ({}) referring to printer {}",
            hw_config.name,
            hw_config.id,
            hw_config.printer_id
        );

    EvaluatedPrinterPresets ret;

    for (const auto& printer_preset : printer_presets) {
        EvaluatedPrinterPreset ep{.hw_config = hw_config};
        ep.preset = preset_from_context<Domain::PrinterSettings, Domain::SLAPrinterSettings>(
            hw_config,
            printer_kind,
            printer_preset
        );
        update_printer_preset_from_hw_config(hw_config, ep.preset.config_box());

        // The values of the other presets come from other_preset_values() only, the saved
        // presets recompute their conditions on these values.
        const auto append = [](Expr::ValueMap& values, const Expr::ValueMap& other_values)
        {
            for (const auto& [name, value] : other_values)
                values[name] = value;
        };
        const Expr::ValueMap printer_preset_values =
            other_preset_values(m_vendor_info, ep.preset.features);
        auto printer_preset_eval_values = printer_tools_values;
        for (auto& v : printer_preset_eval_values) {
            // propagate printer preset features
            append(v, printer_preset_values);
        }
        // also propagate features to printer_values (are reused for tool/material preset evals)
        append(printer_values, printer_preset_values);

        // 2. Print preset
        PresetKind print_kind = Domain::Preset::print_kind(hw_config.technology);
        const PresetCollectionEvaluator print_eval = collection_eval(print_kind);
        auto print_presets = print_eval.eval_preset(printer_preset_eval_values);

        // 3. Tool print presets
        // for each tool
        PresetKind tool_kind = Domain::Preset::tool_print_kind(hw_config.technology);

        for (const auto& print_preset : print_presets) {
            auto evaluated_print_preset = preset_from_context<Domain::PrintSettings, Domain::SLAPrintSettings>(
                hw_config,
                print_kind,
                print_preset
            );
            Domain::Preset::AllToolsEvaluatedToolPrintPresets tools;

            Expr::ValueMap print_values = printer_values;
            append(
                print_values,
                other_preset_values(
                    m_vendor_info,
                    ep.preset.features,
                    &evaluated_print_preset.features,
                    &evaluated_print_preset.config_box()
                )
            );

            if (hw_config.technology == Domain::PrinterTechnology::FFF) {
                const PresetCollectionEvaluator tool_eval = collection_eval(tool_kind);
                for (const auto& tool : hw_config.tools) {
                    Expr::ValueMap tool_values = print_values;
                    append_tool_values(tool_values, tool);

                    // evaluate all variants
                    Domain::Preset::SingleToolEvaluatedToolPrintPresets eval_variants;
                    EvalPresetContexts tool_preset_variants = tool_eval.eval_preset({tool_values});
                    for (const EvalPresetContext& tool_variant : tool_preset_variants) {
                        Domain::Preset::EvaluatedToolPrintPreset evaluated_tool_preset{
                            preset_from_context<Domain::ToolPrintSettings, std::monostate>(
                                hw_config,
                                tool_kind,
                                tool_variant
                            )
                        };
                        fill_missing_tool_overrides_from_print(
                            evaluated_tool_preset,
                            evaluated_print_preset.config_box(),
                            hw_config
                        );
                        eval_variants.push_back(std::move(evaluated_tool_preset));
                    }
                    tools.emplace_back(std::move(eval_variants));
                }
            }

            // 4. Material
            PresetKind mat_kind = Domain::Preset::material_kind(hw_config.technology);

            Domain::Preset::AllToolsEvaluatedMaterialPresets materials;

            using MaterialCache =
                std::map<std::string, Domain::Preset::SingleToolEvaluatedMaterialPresets>;
            MaterialCache material_cache;
            for (const auto& it : Domain::Preset::MaterialIterator{hw_config}) {
                Expr::ValueMap tool_values = print_values;
                const auto& tool = it.tool_config();
                append_tool_values(tool_values, tool);

                // TODO: feeder settings?
                // const auto feeder_count = it.feeder_count();
                // if (feeder_count > 0) {
                //     const auto& feeder = it.feeder_config(feeder_count - 1);
                //     append_feeder_values(feeder_values, feeder);
                // }

                Domain::Preset::SingleToolEvaluatedMaterialPresets variants;
                // Cache key is tool.id because tool_values only depends on
                // print_values (shared) + tool.features (same for same tool.id).
                // If feeder values are added to tool_values, the cache key must
                // include the feeder address as well.
                if (use_material_cache) {
                    if (const auto cache_it = material_cache.find(tool.id);
                        cache_it != material_cache.end())
                    {
                        variants = cache_it->second;
                        materials.emplace_back(std::move(variants));
                        continue;
                    }
                }

                const PresetCollectionEvaluator material_eval = collection_eval(mat_kind);
                auto mat_presets = material_eval.eval_preset({tool_values});
                for (const auto& mat : mat_presets) {
                    variants.emplace_back(
                        preset_from_context<Domain::FilamentSettings, Domain::SLAMaterialSettings>(
                            hw_config,
                            mat_kind,
                            mat
                        ),
                        make_match_rule(mat.features)
                    );
                }
                if (use_material_cache) {
                    material_cache[tool.id] = variants;
                }
                materials.emplace_back(std::move(variants));
            }

            // For FFF add only prints with tools filled. A tool without tool print presets
            // happens e.g. for a print preset whose layer height none of the tool print presets
            // supports, and such a print preset cannot be selected. The same applies to a material
            // slot without material presets.
            const auto is_empty = [](const auto& presets) { return presets.empty(); };
            if (std::ranges::none_of(tools, is_empty) && std::ranges::none_of(materials, is_empty))
            {
                ep.prints.emplace_back(
                    std::move(evaluated_print_preset),
                    std::move(tools),
                    std::move(materials)
                );
            } else {
                SPDLOG_WARN(
                    "Print preset {} for printer {} was removed as it has at least one tool without tool print presets or one material slot without material presets",
                    evaluated_print_preset.name,
                    printer_preset.name
                );
            }
        }

        // deduplicate print presets
        std::map<
            std::string,
            std::vector<std::reference_wrapper<Domain::Preset::EvaluatedPrintPreset>>>
            presets_to_deduplicate;
        Domain::Preset::EvaluatedPrintPresets deduplicated_presets;

        for (auto& print : ep.prints) {
            presets_to_deduplicate[print.preset.name].push_back(std::ref(print));
        }

        const bool needs_deduplication = std::ranges::any_of(
            presets_to_deduplicate | std::views::values,
            [](const auto& ps) { return ps.size() > 1; }
        );
        if (needs_deduplication) {
            //for (auto& [name, presets]: presets_to_deduplicate) {
            for (auto& prints_to_dedup : presets_to_deduplicate | std::views::values) {
                auto it = prints_to_dedup.begin();
                Domain::Preset::EvaluatedPrintPreset& print = it->get();
                std::for_each(++it, prints_to_dedup.end(), [&print](const auto& p)
                {
                    auto preset = p.get();
                    // assert that all preset values for same
                    DEBUG_ASSERT(print.preset.values == preset.preset.values);
                    // Both have a list of tool print presets for every tool of the printer.
                    ASSERT(print.tools.size() == preset.tools.size());
                    // Profiles may define two different print presets with the same name.
                    for (size_t i = 0; i < print.tools.size(); ++i) {
                        if (print.tools[i].size() != preset.tools[i].size()) {
                            SPDLOG_WARN(
                                "Print preset {} is defined more than once with different tool print presets, the first definition is used",
                                print.preset.name
                            );
                            break;
                        }
                    }
                });

                deduplicated_presets.emplace_back(std::move(print));
            }
            ep.prints = std::move(deduplicated_presets);
        }

        ret.emplace_back(std::move(ep));
    }
    return ret;
}

} // namespace Slic3r::Biz::Preset
